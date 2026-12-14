#include "SDK/Messages/SensorLayerMessages.hpp"

#include "Service.hpp"
#include "Commands.hpp"
#include "HistoryFile.hpp"
#include "SDK/Messages/CommandMessages.hpp"
#include "SDK/Messages/MessageGuard.hpp"

#define LOG_MODULE_PRX      "Service"
#define LOG_MODULE_LEVEL    LOG_LEVEL_INFO
#include "SDK/UnaLogger/Logger.h"

Service::Service(SDK::Kernel& kernel)
    : mKernel(SDK::KernelProviderService::GetInstance().getKernel())
    , mGUIStarted(false)
{}

void Service::run()
{
    LOG_INFO("thread started\n");

    while (true) {
        SDK::MessageBase *msg;
        if (mKernel.comm.getMessage(msg, 1000)) {
            // Command handling
            switch (msg->getType()) {
                // Kernel messages
                case SDK::MessageType::COMMAND_APP_STOP:
                    LOG_INFO("Force exit from the application\n");
                    // We must release message because this is the last event.
                    mKernel.comm.releaseMessage(msg);
                    return;

                case SDK::MessageType::COMMAND_APP_NOTIF_GUI_RUN:
                    LOG_INFO("GUI is now running\n");
                    onStartGUI();
                    break;

                case SDK::MessageType::COMMAND_APP_NOTIF_GUI_STOP:
                    LOG_INFO("GUI has stopped\n");
                    onStopGUI();
                    break;

                case CustomMessage::HAPTIC:
                    playHaptic(static_cast<CustomMessage::Haptic*>(msg)->kind);
                    break;

                case CustomMessage::GET_HISTORY:
                    loadHistory();
                    sendHistory();
                    break;

                case CustomMessage::ADD_RESULT: {
                    loadHistory();
                    Rd::Entry e = static_cast<CustomMessage::AddResult*>(msg)->entry;
                    // Trust boundary: the file outlives this build, keep values sane.
                    if (Rd::validEntry(e)) {
                        mHistory.push(e);
                        saveHistory();
                    } else {
                        LOG_WARNING("result out of range, not saved (median %u)\n", e.medianMs);
                    }
                    sendHistory();
                } break;

                case CustomMessage::SET_SETTINGS: {
                    loadHistory();
                    const uint8_t pct = static_cast<CustomMessage::SetSettings*>(msg)->drainedSlowerPct;
                    if (pct >= Rd::kDrainedMinPct && pct <= Rd::kDrainedMaxPct) {
                        mHistory.drainedSlowerPct = pct;
                        saveHistory();
                    } else {
                        LOG_WARNING("threshold %u out of range, not saved\n", pct);
                    }
                    sendHistory();
                } break;

                case CustomMessage::RESET_BASELINE: {
                    loadHistory();
                    mHistory.baselineStartIdx = mHistory.count;
                    saveHistory();
                    sendHistory();
                } break;

                default:
                    break;
            }

            // Release message after processing
            mKernel.comm.releaseMessage(msg);
        }
    }

    LOG_INFO("thread stopped\n");
}

void Service::onStartGUI()
{
    LOG_INFO("GUI started\n");
    mGUIStarted = true;
}

void Service::onStopGUI()
{
    LOG_INFO("GUI stopped\n");
    mGUIStarted = false;
}

namespace
{
constexpr const char* kHistoryFile = "history.bin";
constexpr const char* kHistoryTemp = "history.tmp";
} // namespace

void Service::loadHistory()
{
    if (mHistoryLoaded) {
        return;
    }
    mHistoryLoaded = true;
    Rd::defaultHistory(mHistory);

    auto file = mKernel.fs.file(kHistoryFile);
    if (!file || !file->open(false)) {
        LOG_INFO("no history yet\n");
        return;
    }
    uint8_t buf[Rd::kFileBytes] = {};
    size_t  got = 0;
    const bool ok = file->read(reinterpret_cast<char*>(buf), sizeof buf, got);
    file->close();
    if (!ok) {
        LOG_WARNING("history read failed, starting fresh\n");
        return;
    }
    if (!Rd::decodeFile(buf, static_cast<uint32_t>(got), mHistory)) {
        Rd::defaultHistory(mHistory);
        LOG_WARNING("history file unreadable, starting fresh\n");
        return;
    }
    LOG_INFO("history loaded: %u tests, threshold %u %%\n", mHistory.count,
             mHistory.drainedSlowerPct);
}

void Service::saveHistory()
{
    uint8_t buf[Rd::kFileBytes] = {};
    if (!Rd::encodeFile(mHistory, buf)) {
        LOG_ERROR("history invalid, not written\n");
        return;
    }

    // Whole body + checksum goes to a temp file first; the rename is the
    // commit, so a power cut never leaves a half-written history.
    bool saved = false;
    mKernel.fs.remove(kHistoryTemp);
    auto file = mKernel.fs.file(kHistoryTemp);
    if (file && file->open(true, true)) {
        size_t put = 0;
        const bool ok = file->write(reinterpret_cast<const char*>(buf), sizeof buf, put) &&
                        put == sizeof buf && file->flush();
        file->close();
        if (ok && mKernel.fs.rename(kHistoryTemp, kHistoryFile)) {
            saved = true;
        }
    }

    if (!saved) {
        // Some VFS builds cannot rename. The buffer is already complete and
        // validated, so a direct rewrite is the safe fallback.
        mKernel.fs.remove(kHistoryTemp);
        auto direct = mKernel.fs.file(kHistoryFile);
        if (!direct || !direct->open(true, true)) {
            LOG_ERROR("cannot open %s for writing\n", kHistoryFile);
            return;
        }
        size_t put = 0;
        if (!direct->write(reinterpret_cast<const char*>(buf), sizeof buf, put) ||
            put != sizeof buf) {
            LOG_ERROR("history write failed\n");
        }
        direct->flush();
        direct->close();
    }
}

void Service::sendHistory()
{
    SDK::send_msg<CustomMessage::History>(mKernel, mHistory);
}

uint32_t Service::ParseVersion(const char* str)
{
    if (str == nullptr) {
        return 0;
    }

    typedef union {
        struct {
            uint8_t patch;
            uint8_t minor;
            uint8_t major;
        }ver;
        uint32_t u32;
    } FirmwareVersion_t;

    FirmwareVersion_t v{};

    int major, minor, patch;

    if (sscanf(str, "%d.%d.%d", &major, &minor, &patch) == 3) {
        v.ver.major = static_cast<uint8_t>(major);
        v.ver.minor = static_cast<uint8_t>(minor);
        v.ver.patch = static_cast<uint8_t>(patch);
        return v.u32;
    }

    return 0;
}

void Service::playHaptic(uint32_t kind)
{
    using Vibro  = SDK::Message::RequestVibroPlay;
    using Buzzer = SDK::Message::RequestBuzzerPlay;

    uint8_t effect = Vibro::Effect::SHARP_CLICK_100;   // STIMULUS: crisp tick
    uint32_t beepMs = 0;
    if (kind == static_cast<uint32_t>(CustomMessage::HapticKind::LAPSE)) {
        effect = Vibro::Effect::ALERT_750MS_100;
        beepMs = 300;
    } else if (kind == static_cast<uint32_t>(CustomMessage::HapticKind::FALSE_START)) {
        effect = Vibro::Effect::DOUBLE_CLICK_100;
    } else if (kind == static_cast<uint32_t>(CustomMessage::HapticKind::DONE)) {
        effect = Vibro::Effect::STRONG_BUZZ_100;
        beepMs = 150;
    }

    if (auto* v = mKernel.comm.allocateMessage<Vibro>()) {
        v->notes[0].effect = effect;
        v->notesCount = 1;
        mKernel.comm.sendMessage(v);
        mKernel.comm.releaseMessage(v);
    }
    if (beepMs != 0) {
        if (auto* b = mKernel.comm.allocateMessage<Buzzer>()) {
            b->notes[0].volume = 66;
            b->notes[0].time   = beepMs;
            b->notesCount = 1;
            mKernel.comm.sendMessage(b);
            mKernel.comm.releaseMessage(b);
        }
    }
}
