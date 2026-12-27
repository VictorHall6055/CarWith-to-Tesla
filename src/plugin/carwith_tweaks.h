#ifndef CARWITH_TWEAKS_H
#define CARWITH_TWEAKS_H

#include <X11/Xlib.h>

namespace carwith {

/*
 * Optional, opt-in vehicle data-value tweaks for the Tesla Atom 2026.2.11 QtCar.
 *
 * The settings UI writes the desired state to settings.conf. This class runs
 * in the QtCar process and only touches the native DataValues while the
 * corresponding switch is on. The original value of every entry it changes is
 * captured first and remembered in an X11 root property so it can be restored
 * after a plugin restart, when the switch is turned off, on uninstall, and via
 * the "undo all" button. Nothing here is enabled by default.
 */
class CarWithTweaks {
public:
    explicit CarWithTweaks(Display *dpy);
    ~CarWithTweaks();
    CarWithTweaks(const CarWithTweaks &) = delete;
    CarWithTweaks &operator=(const CarWithTweaks &) = delete;

    void tick();
    void restoreAll();
    void detach();

private:
    enum { kEntryCount = 8, kFeatureCount = 4 };
    enum { kOrigUnknown = 3, kOrigAbsent = 2 };

    Display *d_;
    Atom atomOrig_ = None;
    unsigned char orig_[kEntryCount];
    bool wanted_[kFeatureCount];
    bool havePrefs_ = false;
    unsigned long long lastPollMs_ = 0;

    void pollSettings();
    void applyAll();
    void restoreFeature(int feature);
    void loadOriginals();
    void saveOriginals();
};

} // namespace carwith

#endif /* CARWITH_TWEAKS_H */
