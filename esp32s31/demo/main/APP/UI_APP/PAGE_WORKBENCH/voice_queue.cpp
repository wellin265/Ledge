#include "voice_queue.hpp"

#include <cstddef>
#include <cstdio>

#include "esp_random.h"
#include "ui_board.hpp"
#include "ui_tokens.hpp"

/* 退避 1s / 2s / 4s / 8s，上限 8s（S4 §7.1） */
uint32_t VoiceQueue::backoffMs(uint8_t retries)
{
    uint32_t ms = 1000U;
    for (uint8_t i = 0; i < retries && ms < 8000U; ++i) {
        ms *= 2U;
    }
    return ms > 8000U ? 8000U : ms;
}

void VoiceQueue::makeUuid(char *out, std::size_t outSize)
{
    uint32_t parts[4] = {esp_random(), esp_random(), esp_random(), esp_random()};
    std::snprintf(out, outSize, "%08x-%04x-%04x-%04x-%04x%08x", static_cast<unsigned>(parts[0]),
                  static_cast<unsigned>(parts[1] & 0xFFFFU), static_cast<unsigned>(parts[2] & 0xFFFFU),
                  static_cast<unsigned>(parts[3] & 0xFFFFU), static_cast<unsigned>(parts[1] >> 16),
                  static_cast<unsigned>(parts[2]));
}

void VoiceQueue::setSender(SendFn fn, void *user)
{
    m_send = fn;
    m_sendUser = user;
}

void VoiceQueue::setDropHandler(DropFn fn, void *user)
{
    m_drop = fn;
    m_dropUser = user;
}

void VoiceQueue::setOnline(bool online, uint32_t nowMs)
{
    if (online == m_online) {
        return;
    }
    m_online = online;
    if (online && m_count > 0) {
        /* 恢复后 300ms 开始重发（motion.duration.standard） */
        m_items[m_head].nextTryMs = nowMs + static_cast<uint32_t>(ui::motion(tok::Motion::DurationStandard));
    }
}

bool VoiceQueue::push(uint32_t durationMs, uint32_t nowMs)
{
    if (m_count >= kCapacity) {
        return false;
    }
    if (durationMs > static_cast<uint32_t>(ui::threshold(tok::Threshold::VoiceMaxMs))) {
        return false;
    }

    const uint8_t tail = static_cast<uint8_t>((m_head + m_count) % kCapacity);
    Entry &entry = m_items[tail];
    makeUuid(entry.uuid, sizeof(entry.uuid));
    entry.durationMs = durationMs;
    entry.enqueueMs = nowMs;
    entry.nextTryMs = nowMs;
    entry.retries = 0;
    ++m_count;
    return true;
}

void VoiceQueue::pump(uint32_t nowMs)
{
    /* 过期条目静默丢弃（入队超过 24h）。
       一律用 int32 差值：lv_tick_get() 是 uint32 ms，约 49.7 天回绕，
       直接用无符号差值比较会在回绕后把「刚入队」的条目误判成过期。 */
    while (m_count > 0) {
        const Entry &oldest = m_items[m_head];
        if (static_cast<int32_t>(nowMs - oldest.enqueueMs) <= static_cast<int32_t>(kExpireMs)) {
            break;
        }
        m_head = static_cast<uint8_t>((m_head + 1) % kCapacity);
        --m_count;
    }

    if (!m_online || m_count == 0 || m_sending) {
        return;
    }

    Entry &head = m_items[m_head];
    if (static_cast<int32_t>(nowMs - head.nextTryMs) < 0) {
        return; /* 还没到重试时刻 */
    }

    m_sending = true;
    const bool ok = m_send != nullptr && m_send(head.uuid, head.durationMs, m_sendUser);
    m_sending = false;

    if (ok) {
        m_head = static_cast<uint8_t>((m_head + 1) % kCapacity);
        --m_count;
        return;
    }

    ++head.retries;
    if (head.retries > kMaxRetries) {
        m_head = static_cast<uint8_t>((m_head + 1) % kCapacity);
        --m_count;
        ++m_dropped;
        if (m_drop != nullptr) {
            m_drop(m_dropped, m_dropUser);
        }
        return;
    }
    head.nextTryMs = nowMs + backoffMs(head.retries);
}

void VoiceQueue::clear()
{
    m_head = 0;
    m_count = 0;
    m_dropped = 0;
}

uint8_t VoiceQueue::size() const
{
    return m_count;
}

bool VoiceQueue::empty() const
{
    return m_count == 0;
}

uint8_t VoiceQueue::dropped() const
{
    return m_dropped;
}

void VoiceQueue::debugDropOne()
{
    if (m_count == 0) {
        return;
    }
    m_head = static_cast<uint8_t>((m_head + 1) % kCapacity);
    --m_count;
    ++m_dropped;
    if (m_drop != nullptr) {
        m_drop(m_dropped, m_dropUser);
    }
}
