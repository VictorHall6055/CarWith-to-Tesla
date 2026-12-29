/*
 * Optional reversible DataValue tweaks for CarWith on Tesla Atom 2026.2.11.
 * No code or data from the car firmware is redistributed here; these are the
 * public QtCar DataValue names present in the verified 2026.2.11 binaries.
 */
#include "carwith_values.h"
#include "carwith_tweaks.h"
#include "../common/carwith_build.h"
#include "../common/carwith_protocol.h"

#include <X11/Xatom.h>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>

/* Xlib's Bool macro must not leak into Qt's QVariant::Type names. */
#undef Bool
#undef Status

namespace carwith {
namespace {

struct TweakEntry {
    const char *name;
    bool onValue;
};

// Entries are stored in the same fixed order as orig_ in the header.
const TweakEntry kEntries[] = {
    {"FEATURE_disablePassengerPlay", false},
    {"FEATURE_ignorePassengerPlaySeatSensor", true},
    {"GUI_arcadePassengerPlayAllowed", true},
    {"GUI_theaterIsLimitedToAudioOnly", false},
    {"GUI_browserIsLimitedToAudioOnly", false},
    {"GUI_pesHornSoundEnabled", true}, /* retained for layout parity; horn uses the native switch + ABI patches */
    {"FEATURE_enableSeatAdjustment", true},
    {"GUI_suppressSoftwareUpdatePopup", true},
    {"GUI_mobileCameraAccessEnabled", true},
    {"FEATURE_CamViewerServiceEnabled", true},
};

struct TweakFeature {
    int first;
    int count;
};

const TweakFeature kFeatures[] = {
    {0, 5},  /* 0: theater_drive */
    {0, 0},  /* 1: horn_drive */
    {6, 1},  /* 2: seat_adjust */
    {7, 1},  /* 3: block_ota */
    {0, 0},  /* 4: atom_fullscreen (pure in-memory patches below) */
    {8, 2},  /* 5: sentry_live_cam (in-memory GUI gates + DataValues) */
};

unsigned long long monotonicMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000ULL + (unsigned long long)(ts.tv_nsec / 1000000L);
}

const char *kOrigAtomName = "_CARWITH_TWEAK_ORIG_V1";

static int find_gui_base_cb(struct dl_phdr_info *info, size_t, void *data) {
    if (info->dlpi_name && strstr(info->dlpi_name, "libQtCarGUI.so")) {
        *static_cast<uintptr_t *>(data) = static_cast<uintptr_t>(info->dlpi_addr);
        return 1;
    }
    return 0;
}

const unsigned char kReturnOne6[] = {0xb8, 0x01, 0x00, 0x00, 0x00, 0xc3}; /* mov eax,1; ret */
const unsigned char kMovEaxOne5[] = {0xb8, 0x01, 0x00, 0x00, 0x00};       /* mov eax,1 (replace call) */
const unsigned char kXorEax5[] = {0x31, 0xc0, 0x90, 0x90, 0x90};         /* xor eax,eax; nop3 */
const unsigned char kNop6[] = {0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
unsigned char g_vohico_allow_replacement[8] = {0};

struct PatchDef {
    const char *symbol;
    unsigned int offset;
    unsigned int length;
    const unsigned char *replacement;
    int feature;
};

const PatchDef kPatchDefs[] = {
    /* 0..1: "行驶中观看剧场" */
    {"_ZN12VideoManager28allowVideoPlaybackInAllGearsEv", 0, 6, kReturnOne6, 0},
    {"_ZN12VideoManager30allowVideoAppWindowsInAllGearsEv", 0, 6, kReturnOne6, 0},
    /* 2..5: "行驶中个性喇叭" */
    {"_ZN12VehicleUtils35customPedestrianWarningSoundAllowedEb", 0, 6, kReturnOne6, 1},
    {"_ZN23ExternalSpeakerSettings27externalSpeakerStateChangedEv", 0x24, 5, kMovEaxOne5, 1},
    {"_ZN21ExternalSoundDropdown23updateButtonAvailabiltyEv", 0x2a, 5, kXorEax5, 1},
    {"_ZN21ExternalSoundDropdown17updateActiveStateEv", 0x8a, 5, kXorEax5, 1},
    /* 6..7: Theater launcher gates */
    {"_ZN12VehicleUtils18theaterModeAllowedEv", 0, 6, kReturnOne6, 0},
    {"_ZN14TheaterManager14theaterAllowedEi", 0, 6, kReturnOne6, 0},
    /* 8..15: Second layer Boombox gates */
    {"_ZN23ExternalSpeakerSettings18updateButtonStatesEv", 0x92, 5, kMovEaxOne5, 1},
    {"_ZN23ExternalSpeakerSettings18updateButtonStatesEv", 0x10b, 5, kMovEaxOne5, 1},
    {"_ZN23ExternalSpeakerSettings18updateButtonStatesEv", 0x121, 5, kMovEaxOne5, 1},
    {"_ZN23ExternalSpeakerSettings18updateButtonStatesEv", 0x22d, 5, kMovEaxOne5, 1},
    {"_ZN19ExternalSoundPlayer9playSoundEv", 0x25, 5, kXorEax5, 1},
    {"_ZN22ExternalSpeakerManager12playASSSoundEb", 0xd5, 5, kXorEax5, 1},
    {"_ZN23ExternalSpeakerSettings18makeBoomboxButtonsEv", 0x26a, 5, kXorEax5, 1},
    {"_ZN23ExternalSpeakerSettings18makeBoomboxButtonsEv", 0x406, 5, kXorEax5, 1},
    /* 16: startTheater() FrontDisplay bit clear */
    {"_ZN14TheaterManager12startTheaterERK11TheaterItemi", 0x1fc, 6, kNop6, 0},
    /* 17: placeholder for Vohico vtable slot (filled dynamically below) */
    {"VohicoChromiumWebAppWindow::allowInDrive vtable", 0, 8, g_vohico_allow_replacement, 0},
    /* 18..19: Feature 4 - Atom MCU2 Fullscreen UI (2026.2.11 verified ConfigBoolValue::value() calls) */
    {"_ZN12VehicleUtils28supportsExtendedAutopilotVizEv", 0x1c, 5, kMovEaxOne5, 4},
    {"_ZN12VehicleUtils45allowExtendedAutopilotVizForCurrentShiftStateEv", 0xf4, 5, kMovEaxOne5, 4},
    /* 20..23: Feature 5 - Sentry Mode Live Camera UI gates (2026.2.11 verified) */
    {"_ZN12VehicleUtils22hasMobileDashcamViewerEv", 0, 6, kReturnOne6, 5},
    {"_ZN12VehicleUtils26mobileDashcamViewerEnabledEv", 0, 6, kReturnOne6, 5},
    {"_ZN12VehicleUtils16hasWebcamFeatureEv", 0, 6, kReturnOne6, 5},
    {"_ZN12VehicleUtils15hasWebcamLocaleEv", 0, 6, kReturnOne6, 5},
};

} // namespace

CarWithTweaks::CarWithTweaks(Display *dpy) : d_(dpy) {
    memset(orig_, kOrigUnknown, sizeof(orig_));
    memset(wanted_, 0, sizeof(wanted_));
    if (d_) {
        atomOrig_ = XInternAtom(d_, kOrigAtomName, False);
        atomSettings_ = XInternAtom(d_, CARWITH_TWEAKS_ATOM, False);
        loadOriginals();
    }
    uintptr_t gui_base = 0;
    dl_iterate_phdr(find_gui_base_cb, &gui_base);
    memset(patches_, 0, sizeof(patches_));
    for (int i = 0; i < kPatchCount; ++i) {
        patches_[i].symbol = kPatchDefs[i].symbol;
        patches_[i].offset = kPatchDefs[i].offset;
        patches_[i].length = kPatchDefs[i].length;
        patches_[i].replacement = kPatchDefs[i].replacement;
        patches_[i].feature = kPatchDefs[i].feature;
        if (i == 17) continue; /* Vohico vtable handled below */
        void *fn = dlsym(RTLD_DEFAULT, kPatchDefs[i].symbol);
        patches_[i].available = (fn != nullptr && patches_[i].length <= sizeof(patches_[i].original));
        patches_[i].address = fn ? reinterpret_cast<unsigned char *>(fn) + kPatchDefs[i].offset : nullptr;
        if (i == 16 && gui_base != 0) {
            patches_[i].address = reinterpret_cast<unsigned char *>(gui_base + 0x22b622c);
            patches_[i].available = true;
        }
    }
    if (gui_base != 0) {
        uintptr_t retOne = gui_base + 0x2202f70; /* TheaterWindow::allowInDriveEv */
        memcpy(g_vohico_allow_replacement, &retOne, sizeof(retOne));
        patches_[17].symbol = "VohicoChromiumWebAppWindow::allowInDrive vtable";
        patches_[17].offset = 0;
        patches_[17].length = 8;
        patches_[17].replacement = g_vohico_allow_replacement;
        patches_[17].feature = 0;
        patches_[17].address = reinterpret_cast<unsigned char *>(gui_base + 0x4286180);
        patches_[17].available = true;
    }
}

CarWithTweaks::~CarWithTweaks() {
    restoreAll();
}

void CarWithTweaks::loadOriginals() {
    if (!d_ || atomOrig_ == None) return;
    Atom type = None;
    int fmt = 0;
    unsigned long n = 0, extra = 0;
    unsigned char *data = nullptr;
    if (XGetWindowProperty(d_, DefaultRootWindow(d_), atomOrig_, 0, kEntryCount, False,
                           XA_CARDINAL, &type, &fmt, &n, &extra, &data) == Success && data) {
        if (type == XA_CARDINAL && fmt == 32 && n == kEntryCount && extra == 0) {
            const unsigned long *vals = reinterpret_cast<const unsigned long *>(data);
            for (int i = 0; i < kEntryCount; ++i) {
                unsigned long v = vals[i];
                orig_[i] = (v <= kOrigUnknown) ? (unsigned char)v : (unsigned char)kOrigUnknown;
            }
        }
        XFree(data);
    }
}

void CarWithTweaks::saveOriginals() {
    if (!d_ || atomOrig_ == None) return;
    bool any = false;
    unsigned long vals[kEntryCount];
    for (int i = 0; i < kEntryCount; ++i) {
        vals[i] = orig_[i];
        if (orig_[i] != kOrigUnknown) any = true;
    }
    if (any) {
        XChangeProperty(d_, DefaultRootWindow(d_), atomOrig_, XA_CARDINAL, 32,
                        PropModeReplace, reinterpret_cast<const unsigned char *>(vals), kEntryCount);
    } else {
        XDeleteProperty(d_, DefaultRootWindow(d_), atomOrig_);
    }
    XFlush(d_);
}

void CarWithTweaks::pollSettings() {
    /* carwith-view is root; QtCar runs as user tesla and cannot read its 0600
     * settings.conf. The view publishes the four switch bits on the X root
     * window exactly like the existing layout/restore preferences. */
    Atom type = None;
    int fmt = 0;
    unsigned long n = 0, extra = 0;
    unsigned char *data = nullptr;
    if (XGetWindowProperty(d_, DefaultRootWindow(d_), atomSettings_, 0, kFeatureCount,
                           False, XA_CARDINAL, &type, &fmt, &n, &extra, &data) != Success || !data)
        return;
    if (type == XA_CARDINAL && fmt == 32 && n == kFeatureCount && extra == 0) {
        const unsigned long *vals = reinterpret_cast<const unsigned long *>(data);
        for (int f = 0; f < kFeatureCount; ++f) wanted_[f] = (vals[f] != 0);
        havePrefs_ = true;
    }
    XFree(data);
}

void CarWithTweaks::restoreFeature(int f) {
    const TweakFeature &ft = kFeatures[f];
    bool changed = false;
    for (int i = ft.first; i < ft.first + ft.count; ++i) {
        if (orig_[i] == kOrigUnknown) continue;
        if (orig_[i] <= 1) {
            const QVariant cur = readQtCarValue(kEntries[i].name);
            if (cur.isValid() && cur.type() == QVariant::Bool &&
                cur.toBool() == (orig_[i] != 0)) {
                orig_[i] = kOrigUnknown;
                changed = true;
                continue; /* already at the original value; avoid a redundant native write */
            }
            if (!writeQtCarBool(kEntries[i].name, orig_[i] != 0)) {
                std::fprintf(stderr, "[CarWithTweaks] could not restore %s\n", kEntries[i].name);
                continue; /* keep the original so the next tick can retry */
            }
        }
        orig_[i] = kOrigUnknown;
        changed = true;
    }
    if (changed) saveOriginals();
}

void CarWithTweaks::applyAll() {
    bool originalsChanged = false;
    for (int f = 0; f < kFeatureCount; ++f) {
        const TweakFeature &ft = kFeatures[f];
        if (!wanted_[f]) {
            bool any = false;
            for (int i = ft.first; i < ft.first + ft.count; ++i)
                if (orig_[i] != kOrigUnknown) any = true;
            if (any) restoreFeature(f);
            continue;
        }
        for (int i = ft.first; i < ft.first + ft.count; ++i) {
            const TweakEntry &e = kEntries[i];
            if (orig_[i] == kOrigUnknown) {
                const QVariant cur = readQtCarValue(e.name);
                if (cur.isValid() && cur.type() == QVariant::Bool) {
                    orig_[i] = cur.toBool() ? 1 : 0;
                    originalsChanged = true;
                } else {
                    orig_[i] = kOrigAbsent;
                    originalsChanged = true;
                    std::fprintf(stderr, "[CarWithTweaks] %s unavailable on this QtCar\n", e.name);
                    continue;
                }
            }
            if (orig_[i] == kOrigAbsent) continue;
            const QVariant cur = readQtCarValue(e.name);
            if (cur.isValid() && cur.type() == QVariant::Bool && cur.toBool() == e.onValue)
                continue;
            if (!writeQtCarBool(e.name, e.onValue)) {
                std::fprintf(stderr, "[CarWithTweaks] write rejected for %s\n", e.name);
                orig_[i] = kOrigAbsent;
                originalsChanged = true;
            }
        }
    }
    if (originalsChanged) saveOriginals();
}

void CarWithTweaks::applyPatch(int index, bool enable) {
    BytePatch &p = patches_[index];
    if (!p.available || !p.address) return;
    if (enable == p.active) return;
    const long pageSize = sysconf(_SC_PAGESIZE);
    if (pageSize <= 0) return;
    uintptr_t start = reinterpret_cast<uintptr_t>(p.address) & ~(uintptr_t)(pageSize - 1);
    uintptr_t end = (reinterpret_cast<uintptr_t>(p.address) + p.length + pageSize - 1) &
                    ~(uintptr_t)(pageSize - 1);
    if (mprotect(reinterpret_cast<void *>(start), end - start, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        std::fprintf(stderr, "[CarWithTweaks] mprotect failed for %s: %s\n", p.symbol, strerror(errno));
        return;
    }
    if (enable) {
        memcpy(p.original, p.address, p.length);
        memcpy(p.address, p.replacement, p.length);
    } else {
        memcpy(p.address, p.original, p.length);
    }
    __builtin___clear_cache(reinterpret_cast<char *>(p.address),
                            reinterpret_cast<char *>(p.address) + p.length);
    mprotect(reinterpret_cast<void *>(start), end - start, PROT_READ | PROT_EXEC);
    p.active = enable;
}

void CarWithTweaks::syncPatches() {
    for (int i = 0; i < kPatchCount; ++i) {
        int f = patches_[i].feature;
        bool want = (f >= 0 && f < kFeatureCount) ? wanted_[f] : false;
        applyPatch(i, want);
    }
}

void CarWithTweaks::tick() {
    if (!d_) return;
    const unsigned long long now = monotonicMs();
    if (now - lastPollMs_ < 200ULL) return;
    lastPollMs_ = now;
    pollSettings();
    applyAll();
    syncPatches();
}

void CarWithTweaks::restoreAll() {
    if (!d_) return;
    for (int f = 0; f < kFeatureCount; ++f) restoreFeature(f);
    if (atomOrig_ != None) {
        saveOriginals();
        XFlush(d_);
    }
    for (int i = 0; i < kPatchCount; ++i) applyPatch(i, false);
}

void CarWithTweaks::detach() {
    d_ = nullptr;
    atomOrig_ = None;
}

} // namespace carwith
