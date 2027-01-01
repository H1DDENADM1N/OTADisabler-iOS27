// OTADisabler (iOS 27) - SpringBoard / Preferences runtime guard tweak
//
// Loaded by ellekit (roothide) into com.apple.springboard and
// com.apple.Preferences. It is a defensive guard: when the OTADisabler
// MobileAsset override is active, it re-asserts the badge keys and clears any
// cached SoftwareUpdateServices scan results, so a stale "Software Update
// Available" follow-up / badge cannot survive a respring.
//
// It deliberately performs no method swizzling, so it cannot crash SpringBoard
// on iOS versions where private selectors differ.

typedef unsigned long ulong;

extern const void *CFStringCreateWithCString(const void *alloc, const char *cStr, unsigned int encoding);
extern void CFRelease(const void *cf);
extern void CFPreferencesSetAppValue(const void *key, const void *value, const void *appID);
extern const void *CFPreferencesCopyAppValue(const void *key, const void *appID);
extern int CFPreferencesAppSynchronize(const void *appID);
extern ulong CFGetTypeID(const void *o);
extern ulong CFStringGetTypeID(void);
extern int CFStringGetCString(const void *s, char *buf, long size, unsigned int enc);
extern const void *kCFBooleanFalse;

#define UTF8 0x08000100u
#define TVOS_URL "https://mesu.apple.com/assets/tvOS17DeveloperSeed"
#define DOM_MOBILEASSET "com.apple.MobileAsset"
#define DOM_PREFS "com.apple.Preferences"
#define DOM_SUSETTINGS "com.apple.softwareupdatesettings"

static const void *cfstr(const char *s) { return CFStringCreateWithCString(0, s, UTF8); }

static int override_active(void) {
    const void *d = cfstr(DOM_MOBILEASSET);
    const void *k = cfstr("MobileAssetServerURL-com.apple.MobileAsset.SoftwareUpdate");
    int ok = 0;
    if (d && k) {
        const void *v = CFPreferencesCopyAppValue(k, d);
        if (v) {
            if (CFGetTypeID(v) == CFStringGetTypeID()) {
                char buf[256];
                if (CFStringGetCString(v, buf, sizeof(buf), UTF8)) {
                    const char *want = TVOS_URL;
                    int i = 0;
                    while (buf[i] && want[i] && buf[i] == want[i]) i++;
                    ok = (buf[i] == 0 && want[i] == 0);
                }
            }
            CFRelease(v);
        }
    }
    if (k) CFRelease(k);
    if (d) CFRelease(d);
    return ok;
}

static void set_badge_false(const char *key) {
    const void *d = cfstr(DOM_PREFS), *k = cfstr(key);
    if (d && k) CFPreferencesSetAppValue(k, kCFBooleanFalse, d);
    if (k) CFRelease(k);
    if (d) CFRelease(d);
}

static void clear_scan_key(const char *key) {
    const void *d = cfstr(DOM_SUSETTINGS), *k = cfstr(key);
    if (d && k) CFPreferencesSetAppValue(k, 0, d);
    if (k) CFRelease(k);
    if (d) CFRelease(d);
}

__attribute__((constructor)) static void ota_guard_init(void) {
    if (!override_active()) return;
    set_badge_false("kBadgedForSoftwareUpdateKey");
    set_badge_false("kBadgedForSoftwareUpdateJumpOnceKey");
    {
        const void *d = cfstr(DOM_PREFS);
        if (d) { CFPreferencesAppSynchronize(d); CFRelease(d); }
    }
    clear_scan_key("SUCachedScanResults");
    clear_scan_key("SUCachedScanResultsFingerprint");
    clear_scan_key("SUCachedScanResultsTTL");
    {
        const void *d = cfstr(DOM_SUSETTINGS);
        if (d) { CFPreferencesAppSynchronize(d); CFRelease(d); }
    }
}
