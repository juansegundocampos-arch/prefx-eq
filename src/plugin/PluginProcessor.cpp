#include "PluginProcessor.h"
#include "gui/PluginEditor.h"
#include <cstring>

namespace rq
{
namespace
{
juce::AudioProcessorValueTreeState::ParameterLayout layoutFor (bool post)
{
    if (post) return {};
    return params::createPreLayout();
}

uint32_t makeId()
{
    auto v = (uint32_t) juce::Random::getSystemRandom().nextInt64();
    return v == 0 ? 1u : v;
}

uint32_t hashStatic (const StaticResponse& r, int quality, bool post)
{
    uint32_t h = 2166136261u;
    auto mix = [&] (double v) {
        const auto f = (float) v;
        uint32_t u;
        std::memcpy (&u, &f, 4);
        for (int i = 0; i < 4; ++i) { h ^= (u >> (8 * i)) & 0xffu; h *= 16777619u; }
    };
    mix (quality); mix (post ? 1 : 0); mix (r.driveDb); mix (r.globalMirror);
    for (const auto& b : r.bands)
    {
        mix (b.active ? 1 : 0);
        if (! b.active) continue;
        mix ((int) b.type); mix (b.slopeIndex); mix ((int) b.place); mix (b.f); mix (b.g); mix (b.q); mix (b.mirror);
    }
    return h;
}
} // namespace

ReciprocalProcessor::ReciprocalProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, &undo, isPost ? "ReciprocalPost" : "ReciprocalPre", layoutFor (isPost)),
      instanceId (makeId())
{
    frame     = std::make_unique<LinkFrame>();
    readFrame = std::make_unique<LinkFrame>();
    uiFrame   = std::make_unique<LinkFrame>();
    for (auto& d : dynOffsetUi) d.store (0.0f);

    if constexpr (! isPost)
    {
        cache.attach (apvts);
        group = SharedLink::instance().claimFreeGroup (instanceId);
    }
    startTimerHz (4);
    worker.startThread (juce::Thread::Priority::low);
}

ReciprocalProcessor::~ReciprocalProcessor()
{
    worker.stopThread (2000);
    stopTimer();
    cancelPendingUpdate();
    if constexpr (! isPost)
        SharedLink::instance().release (group.load(), instanceId);
}

// ====================================================================== setup
bool ReciprocalProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return layouts.getMainInputChannelSet() == out;
}

void ReciprocalProcessor::prepareToPlay (double sampleRate, int)
{
    sampleRateUsed = sampleRate;
    const int maxTaps = linearFirLength (sampleRate, 2);
    for (int c = 0; c < 2; ++c)
    {
        buf[c].assign ((size_t) kMaxBlock, 0.0);
        scratch[c].assign ((size_t) kMaxBlock, 0.0);
        delay[c].assign ((size_t) (maxTaps / 2 + kPartition + kMaxBlock + 16), 0.0);
    }
    delayPos = 0;
    conv.prepare (2, maxTaps, kPartition);
    builtHash = 0;
    builtN = 0;
    preEngine.prepare (sampleRate, 2);
    postEngine.prepare (sampleRate, 2);
    frameValid = false;
    prepared = true;

    int lat = 0;
    if constexpr (! isPost)
    {
        cache.read (eq);
        if (eq.global.phase == PhaseMode::Linear)
            lat = linearFirLength (sampleRate, eq.global.linQuality) / 2 + kPartition;
    }
    latencyNow = lat;
    latencyPending = lat;
    setLatencySamples (lat);
}

void ReciprocalProcessor::releaseResources() {}

void ReciprocalProcessor::setLatencyAsync (int samples)
{
    if (latencyPending.exchange (samples) != samples)
        triggerAsyncUpdate();
}

void ReciprocalProcessor::handleAsyncUpdate()
{
    const int l = latencyPending.load();
    if (l != latencyNow.load())
    {
        latencyNow = l;
        setLatencySamples (l);
    }
}

// ====================================================================== processing
void ReciprocalProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    process (buffer, false);
}

void ReciprocalProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // Host bypass of the Pre must also silence the Post's correction: run with forced bypass,
    // which publishes bypass to the link and keeps latency compensation intact.
    process (buffer, true);
}

void ReciprocalProcessor::writeDelay (int n, int nch)
{
    const int size = (int) delay[0].size();
    for (int c = 0; c < nch; ++c)
    {
        int p = delayPos;
        for (int i = 0; i < n; ++i)
        {
            delay[c][(size_t) p] = buf[c][(size_t) i];
            if (++p == size) p = 0;
        }
    }
}

void ReciprocalProcessor::readDelayInto (int n, int nch, int d)
{
    const int size = (int) delay[0].size();
    d = juce::jlimit (0, size - n - 1, d);
    for (int c = 0; c < nch; ++c)
        for (int i = 0; i < n; ++i)
            buf[c][(size_t) i] = delay[c][(size_t) ((delayPos + i - d + size) % size)];
}

void ReciprocalProcessor::process (juce::AudioBuffer<float>& buffer, bool forceBypass)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    const int nch   = juce::jmin (2, getTotalNumInputChannels(), buffer.getNumChannels());
    for (int c = nch; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, total);
    if (! prepared || nch == 0) return;

    const bool showing = editorsOpen.load() > 0;
    if (showing) tapIn.push (buffer.getArrayOfReadPointers(), nch, total);

    for (int off = 0; off < total; off += kMaxBlock)
    {
        const int n = juce::jmin (kMaxBlock, total - off);
        for (int c = 0; c < nch; ++c)
        {
            const float* src = buffer.getReadPointer (c, off);
            for (int i = 0; i < n; ++i) buf[c][(size_t) i] = src[i];
            ptr[c] = buf[c].data();
        }
        writeDelay (n, nch);

        if constexpr (isPost) processPost (n, nch, forceBypass);
        else                  processPre (n, nch, forceBypass);

        delayPos = (delayPos + n) % (int) delay[0].size();
        for (int c = 0; c < nch; ++c)
        {
            float* dst = buffer.getWritePointer (c, off);
            for (int i = 0; i < n; ++i) dst[i] = (float) buf[c][(size_t) i];
        }
    }

    if (showing) tapOut.push (buffer.getArrayOfReadPointers(), nch, total);
}

void ReciprocalProcessor::processPre (int n, int nch, bool forceBypass)
{
    cache.read (eq);
    const bool bypass = eq.global.bypass || forceBypass;
    eq.global.bypass  = bypass;
    const bool linear = eq.global.phase == PhaseMode::Linear;
    const double fs   = sampleRateUsed.load();

    if ((int) linear != lastPhase)
    {
        conv.reset();
        lastPhase = (int) linear;
    }

    frame->blockSeq = ++seq;
    if (! linear)
        preEngine.process (ptr, nch, n, eq, *frame);
    else
    {
        double* sp[2] = { scratch[0].data(), scratch[1].data() };
        for (int c = 0; c < nch; ++c) std::copy (buf[c].begin(), buf[c].begin() + n, scratch[c].begin());
        preEngine.process (sp, nch, n, eq, *frame);
        conv.process (ptr, nch, n);
    }

    const int g = group.load();
    if (g >= 0) SharedLink::instance().publish (g, instanceId, *frame);
    for (int b = 0; b < kMaxBands; ++b) dynOffsetUi[(size_t) b].store (preEngine.dynOffset[(size_t) b], std::memory_order_relaxed);

    const int lat = linear ? linearFirLength (fs, eq.global.linQuality) / 2 + kPartition : 0;
    setLatencyAsync (lat);
    if (bypass) readDelayInto (n, nch, lat);
}

void ReciprocalProcessor::resolvePostGroup()
{
    if (postResolved.load()) return;
    auto& link = SharedLink::instance();
    if (autoLink.load())
    {
        const int g = link.findAutoPairGroup();
        if (g >= 0)
        {
            group = g;
            desiredGroup = g;
            autoLink = false;
            postResolved = true;
        }
        return;
    }
    const int d = desiredGroup.load();
    if (d < 0) { autoLink = true; return; }
    group = d;
    if (link.isAlive (d) && ! link.hasOtherPost (d, instanceId)) { postResolved = true; return; }
    const int alias = link.findMovedAlias (d);
    if (alias >= 0) { group = alias; desiredGroup = alias; postResolved = true; return; }
    if (link.isAlive (d) && ++resolveWaitBlocks > 400) postResolved = true; // share it
}

void ReciprocalProcessor::processPost (int n, int nch, bool forceBypass)
{
    auto& link = SharedLink::instance();
    const double fs = sampleRateUsed.load();
    resolvePostGroup();

    const int g = group.load();
    bool ok = false;
    if (g >= 0 && link.read (g, *readFrame))
    {
        link.touchPost (g, instanceId);
        const bool mismatch = std::abs (readFrame->sampleRate - fs) > 0.5;
        rateMismatch = mismatch;
        if (! mismatch)
        {
            std::swap (frame, readFrame);
            frameValid = true;
            ok = true;
        }
    }
    else if (g >= 0 && frameValid && link.isAlive (g) && ! rateMismatch.load())
        ok = true; // torn read: reuse the last frame
    else
        frameValid = false;

    const bool linear = ok && frame->phase == (int) PhaseMode::Linear;
    const bool bypass = forceBypass || ! ok || frame->bypass != 0;

    if ((int) linear != lastPhase)
    {
        conv.reset();
        postEngine.reset();
        lastPhase = (int) linear;
    }

    if (ok)
    {
        const juce::SpinLock::ScopedTryLockType sl (staticLock);
        if (sl.isLocked())
        {
            postStatic      = StaticResponse::fromFrame (*frame);
            postQuality     = frame->linQuality;
            postStaticValid = linear;
        }
    }

    if (! bypass)
    {
        if (linear) conv.process (ptr, nch, n);
        else        postEngine.process (ptr, nch, n, *frame);
    }
    else
        postEngine.reset();

    const int lat = linear ? linearFirLength (fs, frame->linQuality) / 2 + kPartition : 0;
    setLatencyAsync (lat);
    if (bypass) readDelayInto (n, nch, lat);

    const juce::SpinLock::ScopedTryLockType ul (uiLock);
    if (ul.isLocked())
    {
        if (ok) copyFrame (*uiFrame, *frame);
        uiFrameValid = ok;
    }
}

void ReciprocalProcessor::buildFirIfNeeded()
{
    if (! prepared) return;
    StaticResponse r;
    int q = 1;
    if constexpr (! isPost)
    {
        EqParams e;
        cache.read (e);
        if (e.global.phase != PhaseMode::Linear) return;
        r = StaticResponse::fromParams (e);
        q = e.global.linQuality;
    }
    else
    {
        const juce::SpinLock::ScopedLockType sl (staticLock);
        if (! postStaticValid) return;
        r = postStatic;
        q = postQuality;
    }
    const double fs  = sampleRateUsed.load();
    const int N      = linearFirLength (fs, q);
    const uint32_t h = hashStatic (r, q, isPost);
    if (h == builtHash && N == builtN) return;
    if (conv.hasPending()) return;

    std::array<std::vector<double>, 4> m;
    const bool matrix = designLinearPhaseMatrix (r, isPost, fs, N, m);
    const bool staged = matrix ? conv.setMatrix (m) : conv.setImpulse (m[0]);
    if (staged) { builtHash = h; builtN = N; }
}

// ====================================================================== link API
void ReciprocalProcessor::timerCallback()
{
    auto& link = SharedLink::instance();
    if constexpr (! isPost)
    {
        int g = group.load();
        if (g < 0 || ! link.claimGroup (g, instanceId))
        {
            const int ng = link.claimFreeGroup (instanceId);
            if (ng >= 0) group = ng;
            g = ng;
        }
        if (g >= 0) link.setGroupName (g, trackName.toStdString());
    }
    else
    {
        const int g = group.load();
        if (g >= 0 && postResolved.load()) link.touchPost (g, instanceId);
    }
}

LinkStatus ReciprocalProcessor::linkStatus() const
{
    auto& link = SharedLink::instance();
    LinkStatus s;
    s.group = group.load();
    if (s.group < 0) return s;
    const auto info = link.info (s.group);
    if constexpr (! isPost)
    {
        s.partnerAlive = info.hasPost;
        s.movedOnLoad  = movedOnLoad.load();
        s.movedFrom    = movedFrom.load();
        s.partnerName  = trackName;
    }
    else
    {
        s.partnerAlive    = info.alive;
        s.partnerName     = juce::String::fromUTF8 (info.name.c_str());
        s.rateMismatch    = rateMismatch.load();
        s.sharedWithOther = link.hasOtherPost (s.group, instanceId);
    }
    return s;
}

bool ReciprocalProcessor::selectLinkGroup (int g)
{
    auto& link = SharedLink::instance();
    if (g < 0 || g >= kNumGroups) return false;
    if constexpr (! isPost)
    {
        if (g == group.load()) return true;
        if (! link.claimGroup (g, instanceId)) return false;
        const int old = group.exchange (g);
        link.release (old, instanceId);
        link.setGroupName (g, trackName.toStdString());
        movedOnLoad = false;
        return true;
    }
    else
    {
        desiredGroup = g;
        group = g;
        autoLink = false;
        postResolved = true;
        return true;
    }
}

void ReciprocalProcessor::setPostAuto()
{
    autoLink = true;
    postResolved = false;
    desiredGroup = -1;
    group = -1;
}

bool ReciprocalProcessor::getUiFrame (LinkFrame& out)
{
    const juce::SpinLock::ScopedLockType ul (uiLock);
    copyFrame (out, *uiFrame);
    return uiFrameValid;
}

// ====================================================================== A/B
void ReciprocalProcessor::switchAB (int slot)
{
    if (isPost || slot == abCurrent || slot < 0 || slot > 1) return;
    abStates[(size_t) abCurrent] = apvts.copyState();
    if (abStates[(size_t) slot].isValid())
        apvts.replaceState (abStates[(size_t) slot].createCopy());
    abCurrent = slot;
}

void ReciprocalProcessor::copyAToB()
{
    abStates[(size_t) (1 - abCurrent)] = apvts.copyState();
}

// ====================================================================== state
void ReciprocalProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree st;
    if constexpr (! isPost)
    {
        st = apvts.copyState();
        st.setProperty ("linkGroup", group.load(), nullptr);
        st.setProperty ("abCurrent", abCurrent, nullptr);
        st.setProperty ("preset", presets.currentName, nullptr);
        juce::ValueTree ab ("AB");
        for (int i = 0; i < 2; ++i)
            if (abStates[(size_t) i].isValid())
                ab.appendChild (abStates[(size_t) i].createCopy().setProperty ("slot", i, nullptr), nullptr);
        st.appendChild (ab, nullptr);
    }
    else
    {
        st = juce::ValueTree ("ReciprocalPost");
        st.setProperty ("linkGroup", autoLink.load() ? -1 : desiredGroup.load(), nullptr);
    }
    st.setProperty ("range", displayRange, nullptr);
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, dest);
}

void ReciprocalProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (! xml) return;
    auto st = juce::ValueTree::fromXml (*xml);
    displayRange = juce::jlimit (3, 36, (int) st.getProperty ("range", 12));
    const int g  = (int) st.getProperty ("linkGroup", -1);

    if constexpr (! isPost)
    {
        if (! st.hasType (apvts.state.getType())) return;
        auto ab = st.getChildWithName ("AB");
        for (int i = 0; i < 2; ++i) abStates[(size_t) i] = {};
        if (ab.isValid())
        {
            for (auto c : ab)
            {
                const int slot = (int) c.getProperty ("slot", 0);
                if (slot == 0 || slot == 1) abStates[(size_t) slot] = c.createCopy();
            }
            st.removeChild (ab, nullptr);
        }
        abCurrent = juce::jlimit (0, 1, (int) st.getProperty ("abCurrent", 0));
        presets.currentName = st.getProperty ("preset", "Init").toString();
        apvts.replaceState (st);

        auto& link = SharedLink::instance();
        if (g >= 0 && g < kNumGroups && g != group.load())
        {
            if (link.claimGroup (g, instanceId))
            {
                const int old = group.exchange (g);
                link.release (old, instanceId);
                movedOnLoad = false;
            }
            else
            {
                // Someone (a duplicated track) already owns it: stay on our free group and
                // leave a breadcrumb so the duplicated Post can follow us.
                movedOnLoad = true;
                movedFrom   = g;
                link.setMovedFrom (group.load(), g);
            }
        }
    }
    else
    {
        resolveWaitBlocks = 0;
        if (g >= 0 && g < kNumGroups)
        {
            desiredGroup = g;
            group = g;
            autoLink = false;
        }
        else
        {
            desiredGroup = -1;
            autoLink = true;
        }
        postResolved = false;
    }
}

void ReciprocalProcessor::updateTrackProperties (const TrackProperties& p)
{
    trackName = p.name;
}

juce::AudioProcessorEditor* ReciprocalProcessor::createEditor()
{
    return new ReciprocalEditor (*this);
}

} // namespace rq

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new rq::ReciprocalProcessor();
}
