#include "vk_fill.h"

#include <iterator>
#include <map>
#include <mutex>
#include <utility>

#include "vk_assets.h"
#include "vk_cmd.h"
#include "vk_image.h"
#include "vk_internal.h"
#include "vk_work.h"

namespace vk {

namespace {

/// So many uploads that no submission has taken are sent without one: their staging memory is used again
constexpr size_t kMostReady = 64;

struct Filled {
    Image* im;
    std::vector<Upload> uploads;
};
struct Sent {
    Image* im;
    uint64_t value;
};

// (never destroyed: loads go on until the process ends)
std::mutex& s_Mutex = *new std::mutex;
uint64_t s_Begun = 0;
std::map<uint64_t, work::TicketRef>& s_Open = *new std::map<uint64_t, work::TicketRef>;   // by number: not ready yet
std::vector<Filled>& s_Ready = *new std::vector<Filled>;
bool s_IsSendAsked = false;
std::vector<Sent>& s_Sent = *new std::vector<Sent>;   // on the GPU, which writes the image

void Run(Image& im, uint32_t rec, uint64_t number) {
    Filled filled{&im, {}};
    assets_fill(im, rec, filled.uploads);
    bool asks = false;
    {
        const std::lock_guard lock(s_Mutex);
        s_Ready.push_back(std::move(filled));
        s_Open.erase(number);
        if (s_Ready.size() >= kMostReady) asks = !std::exchange(s_IsSendAsked, true);
    }
    if (asks) sync_send_fills();
}

}  // namespace

void fill_begin(Image& im, uint32_t rec) {
    work::TicketRef ticket;
    {
        const std::lock_guard lock(s_Mutex);
        const uint64_t number = ++s_Begun;
        ticket = work::make([&im, rec, number] { Run(im, rec, number); });
        s_Open.emplace(number, ticket);
        work::push(ticket, work::P0);
    }
}

uint64_t fills_begun() {
    const std::lock_guard lock(s_Mutex);
    return s_Begun;
}

bool fills_due() {
    const std::lock_guard lock(s_Mutex);
    return !s_Open.empty() || !s_Ready.empty();
}

void fills_take(uint64_t count, uint64_t value, std::vector<VkCommandBuffer>& cbs) {
    std::vector<work::TicketRef> needed;
    {
        const std::lock_guard lock(s_Mutex);
        s_IsSendAsked = true;   // (this takes what is ready, also what it runs itself)
        for (const auto& [number, ticket] : s_Open) {
            if (number > count) break;
            needed.push_back(ticket);
        }
    }
    for (const work::TicketRef& ticket : needed) work::bump(ticket, work::PW);
    for (const work::TicketRef& ticket : needed) work::run_here(ticket);

    const std::lock_guard lock(s_Mutex);
    for (const Filled& filled : s_Ready) {
        for (const Upload& upload : filled.uploads) {
            cbs.push_back(upload.cb);
            upload_sent(upload, value);
        }
        s_Sent.push_back({filled.im, value});
    }
    s_Ready.clear();
    s_IsSendAsked = false;
}

void fills_present() {
    std::vector<Image*> done;
    {
        const std::lock_guard lock(s_Mutex);
        std::erase_if(s_Sent, [&, value = sync_completed()](const Sent& sent) {
            if (sent.value > value) return false;
            done.push_back(sent.im);
            return true;
        });
    }
    for (Image* im : done) image_unhold(im);
}

}  // namespace vk
