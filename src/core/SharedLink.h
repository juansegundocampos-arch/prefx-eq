#pragma once
// Reciprocal EQ - links Pre and Post instances.
//
// Uses a named shared-memory block, so the link works even though "Reciprocal Pre" and
// "Reciprocal Post" are separate plugin binaries, and even in hosts that sandbox plugins
// in separate processes. Each of kNumGroups slots is one Pre/Post pair; a Pre owns a slot,
// publishes a LinkFrame every block (seqlock), Posts read it.
#include "LinkFrame.h"
#include <atomic>
#include <string>

namespace rq
{
constexpr int kNumGroups = 32;

struct GroupInfo
{
    bool alive = false;       // a live Pre owns it
    bool hasPost = false;     // a live Post reads it
    std::string name;         // track name of the Pre (if host provides it)
};

class SharedLink
{
public:
    static SharedLink& instance();

    bool isValid() const noexcept { return base != nullptr; }
    bool isShared() const noexcept { return shared; }

    // ---- Pre side
    int claimFreeGroup (uint32_t ownerId) noexcept;           // -1 if none
    bool claimGroup (int g, uint32_t ownerId) noexcept;       // false if a live other Pre owns it
    void release (int g, uint32_t ownerId) noexcept;
    bool isOwnedBy (int g, uint32_t ownerId) const noexcept;
    void heartbeat (int g, uint32_t ownerId) noexcept;
    void setGroupName (int g, const std::string& name) noexcept;
    void publish (int g, uint32_t ownerId, const LinkFrame& f) noexcept;

    // ---- Post side
    int findAutoPairGroup() const noexcept;                   // newest live group without a Post
    void touchPost (int g, uint32_t postId) noexcept;
    bool hasOtherPost (int g, uint32_t postId) const noexcept;
    bool isAlive (int g) const noexcept;
    // Duplicated tracks: a Pre that restored group `from` but found it taken moves to a new
    // group and records where it came from, so the duplicated Post can follow it.
    void setMovedFrom (int g, int from) noexcept;
    int findMovedAlias (int from) const noexcept;
    bool read (int g, LinkFrame& out) const noexcept;         // false if no live Pre / torn

    GroupInfo info (int g) const;
    static uint64_t nowMs() noexcept;

private:
    SharedLink();
    ~SharedLink();
    struct Slot;
    struct Header;
    Slot* slot (int g) const noexcept;

    void* base = nullptr;
    size_t bytes = 0;
    bool shared = false;
    void* handle = nullptr;
};

void copyFrame (LinkFrame& dst, const LinkFrame& src) noexcept;

} // namespace rq
