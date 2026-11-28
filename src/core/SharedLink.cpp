#include "SharedLink.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <new>

#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <fcntl.h>
 #include <sys/mman.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

namespace rq
{
static_assert (std::atomic<uint32_t>::is_always_lock_free, "need lock-free atomics");
static_assert (std::atomic<uint64_t>::is_always_lock_free, "need lock-free atomics");

namespace
{
constexpr uint32_t kMagic   = 0x52514C4B; // "RQLK"
constexpr uint32_t kVersion = 1;
constexpr uint64_t kStaleMs = 3000;
constexpr uint64_t kPostStaleMs = 1500;
}

struct SharedLink::Header
{
    std::atomic<uint32_t> magic;
    std::atomic<uint32_t> version;
    std::atomic<uint64_t> counter;
};

struct SharedLink::Slot
{
    std::atomic<uint32_t> owner;
    std::atomic<uint64_t> ownerBeat;
    std::atomic<uint64_t> createdAt;
    std::atomic<uint32_t> postOwner;
    std::atomic<uint64_t> postBeat;
    std::atomic<uint32_t> seq;
    std::atomic<uint32_t> nameSeq;
    std::atomic<int32_t> movedFrom; // group+1, 0 = none
    char name[64];
    LinkFrame frame;
};

namespace
{
constexpr size_t headerBytes() { return 64; }
}

uint64_t SharedLink::nowMs() noexcept
{
    using namespace std::chrono;
    return (uint64_t) duration_cast<milliseconds> (steady_clock::now().time_since_epoch()).count() + 1;
}

SharedLink& SharedLink::instance()
{
    static SharedLink link;
    return link;
}

SharedLink::SharedLink()
{
    bytes = headerBytes() + sizeof (Slot) * kNumGroups;
#if defined(_WIN32)
    HANDLE h = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, (DWORD) ((uint64_t) bytes >> 32),
                                   (DWORD) (bytes & 0xffffffffu), L"Local\\ReciprocalEQ_Link_v2");
    if (h != nullptr)
    {
        base = MapViewOfFile (h, FILE_MAP_ALL_ACCESS, 0, 0, bytes);
        if (base != nullptr) { handle = h; shared = true; }
        else CloseHandle (h);
    }
#else
    int fd = shm_open ("/RecipEQLink2", O_CREAT | O_RDWR, 0600);
    if (fd >= 0)
    {
        struct stat st {};
        if (fstat (fd, &st) == 0 && (size_t) st.st_size < bytes)
            if (ftruncate (fd, (off_t) bytes) != 0) { close (fd); fd = -1; }
        void* p = fd < 0 ? MAP_FAILED : mmap (nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (fd >= 0) close (fd);
        if (p != MAP_FAILED) { base = p; shared = true; }
    }
#endif
    if (base == nullptr)
    {
        // Fallback: process-local memory (still links instances inside one process).
        base = ::operator new (bytes, std::nothrow);
        if (base) std::memset (base, 0, bytes);
        shared = false;
    }
    if (base)
    {
        auto* hd = static_cast<Header*> (base);
        uint32_t expect = 0;
        if (hd->magic.compare_exchange_strong (expect, kMagic))
            hd->version.store (kVersion);
    }
}

SharedLink::~SharedLink()
{
#if defined(_WIN32)
    if (shared) { UnmapViewOfFile (base); CloseHandle ((HANDLE) handle); }
#else
    if (shared) munmap (base, bytes);
#endif
    else if (base) ::operator delete (base);
}

SharedLink::Slot* SharedLink::slot (int g) const noexcept
{
    if (base == nullptr || g < 0 || g >= kNumGroups) return nullptr;
    return reinterpret_cast<Slot*> (static_cast<char*> (base) + headerBytes() + sizeof (Slot) * (size_t) g);
}

static bool aliveOwner (uint32_t owner, uint64_t beat, uint64_t now) noexcept
{
    return owner != 0 && now - beat < kStaleMs;
}

int SharedLink::claimFreeGroup (uint32_t id) noexcept
{
    for (int g = 0; g < kNumGroups; ++g)
        if (claimGroup (g, id) && slot (g)->owner.load() == id)
            return g;
    return -1;
}

bool SharedLink::claimGroup (int g, uint32_t id) noexcept
{
    auto* s = slot (g);
    if (! s) return false;
    const uint64_t now = nowMs();
    uint32_t cur = s->owner.load();
    if (cur == id) { s->ownerBeat.store (now); return true; }
    if (aliveOwner (cur, s->ownerBeat.load(), now)) return false;
    if (! s->owner.compare_exchange_strong (cur, id)) return false;
    s->ownerBeat.store (now);
    s->createdAt.store (static_cast<Header*> (base)->counter.fetch_add (1) + 1);
    s->postOwner.store (0);
    s->postBeat.store (0);
    s->movedFrom.store (0);
    s->name[0] = 0;
    return true;
}

void SharedLink::release (int g, uint32_t id) noexcept
{
    if (auto* s = slot (g))
    {
        uint32_t cur = id;
        if (s->owner.compare_exchange_strong (cur, 0u))
        {
            s->ownerBeat.store (0);
            s->name[0] = 0;
        }
    }
}

bool SharedLink::isOwnedBy (int g, uint32_t id) const noexcept
{
    auto* s = slot (g);
    return s && s->owner.load() == id;
}

void SharedLink::heartbeat (int g, uint32_t id) noexcept
{
    if (auto* s = slot (g))
        if (s->owner.load() == id) s->ownerBeat.store (nowMs());
}

void SharedLink::setGroupName (int g, const std::string& name) noexcept
{
    if (auto* s = slot (g))
    {
        s->nameSeq.fetch_add (1);
        std::strncpy (s->name, name.c_str(), sizeof (s->name) - 1);
        s->name[sizeof (s->name) - 1] = 0;
        s->nameSeq.fetch_add (1);
    }
}

void copyFrame (LinkFrame& d, const LinkFrame& s) noexcept
{
    const int ns = std::max (0, std::min (s.numSub, kMaxSub));
    d.sampleRate = s.sampleRate; d.blockSeq = s.blockSeq; d.numSamples = s.numSamples; d.numSub = ns;
    d.phase = s.phase; d.linQuality = s.linQuality; d.bypass = s.bypass; d.globalMirror = s.globalMirror;
    d.tDrive = s.tDrive; d.paramHash = s.paramHash; d.bands = s.bands;
    const size_t nb = (size_t) ns * sizeof (float);
    for (int b = 0; b < kMaxBands; ++b)
    {
        std::memcpy (d.freq[b], s.freq[b], nb);
        std::memcpy (d.gain[b], s.gain[b], nb);
        std::memcpy (d.q[b], s.q[b], nb);
        d.dynOffset[b] = s.dynOffset[b];
    }
    std::memcpy (d.drive, s.drive, nb);
}

void SharedLink::publish (int g, uint32_t id, const LinkFrame& f) noexcept
{
    auto* s = slot (g);
    if (! s || s->owner.load (std::memory_order_relaxed) != id) return;
    s->seq.fetch_add (1, std::memory_order_acq_rel);  // odd: writing
    std::atomic_thread_fence (std::memory_order_release);
    copyFrame (s->frame, f);
    std::atomic_thread_fence (std::memory_order_release);
    s->seq.fetch_add (1, std::memory_order_release);  // even: stable
    s->ownerBeat.store (nowMs(), std::memory_order_relaxed);
}

bool SharedLink::read (int g, LinkFrame& out) const noexcept
{
    auto* s = slot (g);
    if (! s || ! aliveOwner (s->owner.load(), s->ownerBeat.load(), nowMs())) return false;
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const uint32_t a = s->seq.load (std::memory_order_acquire);
        if (a & 1u) continue;
        copyFrame (out, s->frame);
        std::atomic_thread_fence (std::memory_order_acquire);
        if (s->seq.load (std::memory_order_relaxed) == a) return true;
    }
    return false;
}

int SharedLink::findAutoPairGroup() const noexcept
{
    const uint64_t now = nowMs();
    int best = -1;
    uint64_t bestAt = 0;
    for (int g = 0; g < kNumGroups; ++g)
    {
        auto* s = slot (g);
        if (! s || ! aliveOwner (s->owner.load(), s->ownerBeat.load(), now)) continue;
        const bool hasPost = s->postOwner.load() != 0 && now - s->postBeat.load() < kPostStaleMs;
        if (hasPost) continue;
        const uint64_t at = s->createdAt.load();
        if (best < 0 || at > bestAt) { best = g; bestAt = at; }
    }
    return best;
}

void SharedLink::touchPost (int g, uint32_t id) noexcept
{
    if (auto* s = slot (g)) { s->postOwner.store (id); s->postBeat.store (nowMs()); }
}

bool SharedLink::hasOtherPost (int g, uint32_t id) const noexcept
{
    auto* s = slot (g);
    if (! s) return false;
    const uint32_t p = s->postOwner.load();
    return p != 0 && p != id && nowMs() - s->postBeat.load() < kPostStaleMs;
}

bool SharedLink::isAlive (int g) const noexcept
{
    auto* s = slot (g);
    return s && aliveOwner (s->owner.load(), s->ownerBeat.load(), nowMs());
}

void SharedLink::setMovedFrom (int g, int from) noexcept
{
    if (auto* s = slot (g)) s->movedFrom.store (from + 1);
}

int SharedLink::findMovedAlias (int from) const noexcept
{
    const uint64_t now = nowMs();
    for (int g = 0; g < kNumGroups; ++g)
    {
        auto* s = slot (g);
        if (s && s->movedFrom.load() == from + 1 && aliveOwner (s->owner.load(), s->ownerBeat.load(), now))
        {
            const bool hasPost = s->postOwner.load() != 0 && now - s->postBeat.load() < kPostStaleMs;
            if (! hasPost) return g;
        }
    }
    return -1;
}

GroupInfo SharedLink::info (int g) const
{
    GroupInfo i;
    auto* s = slot (g);
    if (! s) return i;
    const uint64_t now = nowMs();
    i.alive   = aliveOwner (s->owner.load(), s->ownerBeat.load(), now);
    i.hasPost = s->postOwner.load() != 0 && now - s->postBeat.load() < kPostStaleMs;
    if (i.alive)
    {
        char tmp[64];
        for (int attempt = 0; attempt < 4; ++attempt)
        {
            const uint32_t a = s->nameSeq.load();
            std::memcpy (tmp, s->name, sizeof (tmp));
            if (! (a & 1u) && s->nameSeq.load() == a) break;
        }
        tmp[63] = 0;
        i.name = tmp;
    }
    return i;
}

} // namespace rq
