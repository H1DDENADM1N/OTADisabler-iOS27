// otadisablerctl - OTADisabler (iOS 27) control helper
//
// Applies / restores the OTA blocking configuration on iOS 27 (roothide):
//   * MobileAsset software-update server URL + audience -> tvOS seed, so scans
//     never see an iOS update (same mechanism as a tvOS beta profile).
//   * com.apple.Preferences software-update badge keys -> false.
//   * clears the cached SoftwareUpdateServices scan + downloaded OTA assets.
//   * restarts the OTA daemons and opens Settings > General > Software Update
//     (via uikittools' uiopen) so softwareupdateservicesd rescans: it removes
//     the "Software Update Available" follow-up and its Settings badge (apply)
//     or offers the update again (restore).
//
// Build: arm64e Mach-O, links CoreFoundation/libSystem, ad-hoc signed with
// platform-application + no-sandbox entitlements.

typedef unsigned long ulong;
typedef unsigned int uint;

// ---- CoreFoundation ----
extern const void *CFStringCreateWithCString(const void *alloc, const char *cStr, unsigned int encoding);
extern void CFRelease(const void *cf);
extern void CFPreferencesSetAppValue(const void *key, const void *value, const void *appID);
extern const void *CFPreferencesCopyAppValue(const void *key, const void *appID);
extern int CFPreferencesAppSynchronize(const void *appID);
extern ulong CFGetTypeID(const void *o);
extern ulong CFStringGetTypeID(void);
extern int CFStringGetCString(const void *s, char *buf, long size, unsigned int enc);
extern const void *kCFBooleanFalse;

// ---- libSystem ----
extern int access(const char *path, int mode);
extern int fork(void);
extern int waitpid(int pid, int *status, int options);
extern void _exit(int code);
extern int setuid(unsigned int uid);
extern int setgid(unsigned int gid);
extern int setenv(const char *name, const char *value, int overwrite);
extern int posix_spawn(int *pid, const char *path, const void *fa, const void *attr, char *const argv[], char *const envp[]);
extern char ***_NSGetEnviron(void);
extern int printf(const char *fmt, ...);
extern int snprintf(char *buf, ulong n, const char *fmt, ...);
extern unsigned int sleep(unsigned int sec);
extern int unlink(const char *path);
extern int rmdir(const char *path);
extern void *opendir(const char *path);
extern void *readdir(void *dir);
extern int closedir(void *dir);
extern unsigned long strlen(const char *s);
extern int strcmp(const char *a, const char *b);
extern char *strstr(const char *h, const char *n);
extern char *strncpy(char *d, const char *s, ulong n);
extern int chown(const char *path, unsigned int uid, unsigned int gid);
extern int chmod(const char *path, unsigned int mode);
extern int open(const char *path, int flags, unsigned int mode);
extern long read(int fd, void *buf, ulong n);
extern long write(int fd, const void *buf, ulong n);
extern int close(int fd);
extern int atoi(const char *s);
extern int usleep(unsigned int usec);

// ---- libsqlite3 (system library in the dyld shared cache) ----
extern int sqlite3_open(const char *filename, void **ppDb);
extern int sqlite3_close(void *db);
extern int sqlite3_busy_timeout(void *db, int ms);
extern int sqlite3_exec(void *db, const char *sql, int (*cb)(void *, int, char **, char **), void *arg, char **errmsg);

#define UTF8 0x08000100u
#define TVOS_URL "https://mesu.apple.com/assets/tvOS17DeveloperSeed"
#define TVOS_AUDIENCE "0e718292-408a-463d-bcc5-8ffc4bdeaabf"
#define MOBILE_UID 501

#define DOM_MOBILEASSET "com.apple.MobileAsset"
#define DOM_PREFS "com.apple.Preferences"
#define DOM_SUSETTINGS "com.apple.softwareupdatesettings"

#define FOLLOWUP_DB "/var/mobile/Library/CoreFollowUp/items.db"
#define ICLOUD_FOLLOWUP_UUID "com.apple.AAFollowUpIdentifier.StartUsing"

static const char *kMobileAssetURLKeys[] = {
    "MobileAssetServerURL-com.apple.MobileAsset.SoftwareUpdate",
    "MobileAssetServerURL-com.apple.MobileAsset.RecoveryOSUpdate",
    "MobileAssetServerURL-com.apple.MobileAsset.MobileSoftwareUpdate.UpdateBrain",
    "MobileAssetServerURL-com.apple.MobileAsset.RecoveryOSUpdateBrain",
    0
};
static const char *kMobileAssetAudienceKey = "MobileAssetAssetAudience";
static const char *kMobileAssetBoolKeys[] = {
    "MobileAssetSUAllowOSVersionChange",
    "MobileAssetSUAllowSameVersionFullReplacement",
    0
};
static const char *kBadgeKeys[] = {
    "kBadgedForSoftwareUpdateKey",
    "kBadgedForSoftwareUpdateJumpOnceKey",
    0
};
static const char *kScanKeys[] = {
    "SUCachedScanResults",
    "SUCachedScanResultsFingerprint",
    "SUCachedScanResultsTTL",
    0
};

static const void *cfstr(const char *s) {
    return CFStringCreateWithCString(0, s, UTF8);
}

static void pref_set_str(const char *domain, const char *key, const char *val) {
    const void *d = cfstr(domain), *k = cfstr(key), *v = cfstr(val);
    if (d && k && v) CFPreferencesSetAppValue(k, v, d);
    if (v) CFRelease(v);
    if (k) CFRelease(k);
    if (d) CFRelease(d);
}

static void pref_set_false(const char *domain, const char *key) {
    const void *d = cfstr(domain), *k = cfstr(key);
    if (d && k) CFPreferencesSetAppValue(k, kCFBooleanFalse, d);
    if (k) CFRelease(k);
    if (d) CFRelease(d);
}

static void pref_delete(const char *domain, const char *key) {
    const void *d = cfstr(domain), *k = cfstr(key);
    if (d && k) CFPreferencesSetAppValue(k, 0, d);
    if (k) CFRelease(k);
    if (d) CFRelease(d);
}

static void pref_sync(const char *domain) {
    const void *d = cfstr(domain);
    if (d) { CFPreferencesAppSynchronize(d); CFRelease(d); }
}

static int pref_equal_str(const char *domain, const char *key, const char *want) {
    const void *d = cfstr(domain), *k = cfstr(key);
    int ok = 0;
    if (d && k) {
        const void *v = CFPreferencesCopyAppValue(k, d);
        if (v) {
            if (CFGetTypeID(v) == CFStringGetTypeID()) {
                char buf[256];
                if (CFStringGetCString(v, buf, sizeof(buf), UTF8) && strcmp(buf, want) == 0) ok = 1;
            }
            CFRelease(v);
        }
    }
    if (k) CFRelease(k);
    if (d) CFRelease(d);
    return ok;
}

static int pref_has_key(const char *domain, const char *key) {
    const void *d = cfstr(domain), *k = cfstr(key);
    int ok = 0;
    if (d && k) {
        const void *v = CFPreferencesCopyAppValue(k, d);
        if (v) { ok = 1; CFRelease(v); }
    }
    if (k) CFRelease(k);
    if (d) CFRelease(d);
    return ok;
}

// ---- per-user preference operations ----

static void apply_prefs_user(void) {
    int i;
    for (i = 0; kMobileAssetURLKeys[i]; i++) pref_set_str(DOM_MOBILEASSET, kMobileAssetURLKeys[i], TVOS_URL);
    pref_set_str(DOM_MOBILEASSET, kMobileAssetAudienceKey, TVOS_AUDIENCE);
    for (i = 0; kMobileAssetBoolKeys[i]; i++) pref_set_false(DOM_MOBILEASSET, kMobileAssetBoolKeys[i]);
    pref_sync(DOM_MOBILEASSET);
    for (i = 0; kBadgeKeys[i]; i++) pref_set_false(DOM_PREFS, kBadgeKeys[i]);
    pref_sync(DOM_PREFS);
}

static void clear_scan_cache(void) {
    int i;
    for (i = 0; kScanKeys[i]; i++) pref_delete(DOM_SUSETTINGS, kScanKeys[i]);
    pref_sync(DOM_SUSETTINGS);
}

static void restore_prefs_user(void) {
    int i;
    for (i = 0; kMobileAssetURLKeys[i]; i++) pref_delete(DOM_MOBILEASSET, kMobileAssetURLKeys[i]);
    pref_delete(DOM_MOBILEASSET, kMobileAssetAudienceKey);
    for (i = 0; kMobileAssetBoolKeys[i]; i++) pref_delete(DOM_MOBILEASSET, kMobileAssetBoolKeys[i]);
    pref_sync(DOM_MOBILEASSET);
    for (i = 0; kBadgeKeys[i]; i++) pref_delete(DOM_PREFS, kBadgeKeys[i]);
    pref_sync(DOM_PREFS);
}

// Fork the mobile-user worker *before* CoreFoundation is touched by the parent:
// after CF/ObjC has been initialized, fork() followed by ObjC calls in the child
// trips libobjc's fork-safety abort (objc_initializeAfterForkError).
static void fork_mobile_worker(int mode /* 0=apply, 1=restore */) {
    int p = fork();
    if (p == 0) {
        setgid(MOBILE_UID);
        setuid(MOBILE_UID);
        if (mode == 0) apply_prefs_user(); else restore_prefs_user();
        clear_scan_cache();
        _exit(0);
    }
    if (p > 0) { int st = 0; waitpid(p, &st, 0); }
}

// ---- filesystem helpers ----

static const char *root_prefix(void) {
    static const char pfx[] = "/rootfs";
    if (access("/rootfs/System/Library", 0) == 0) return pfx;
    return "";
}

static int is_dot_entry(const char *n) {
    return (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0)));
}

static void rm_rf(const char *path, int depth) {
    if (depth > 24) return;
    void *dir = opendir(path);
    if (dir) {
        char child[1024];
        for (;;) {
            // struct dirent (64-bit Darwin): d_ino(8) d_seekoff(8) d_reclen(2) d_namlen(2) d_type(1) d_name[]
            unsigned char *ent = (unsigned char *)readdir(dir);
            if (!ent) break;
            const char *name = (const char *)(ent + 21);
            if (is_dot_entry(name)) continue;
            snprintf(child, sizeof(child), "%s/%s", path, name);
            rm_rf(child, depth + 1);
        }
        closedir(dir);
        rmdir(path);
        return;
    }
    unlink(path);
}

static void clean_ota_assets(void) {
    const char *pfx = root_prefix();
    const char *dirs[] = {
        "/var/MobileSoftwareUpdate/MobileAsset/AssetsV2/com_apple_MobileAsset_SoftwareUpdate",
        "/var/MobileSoftwareUpdate/MobileAsset/AssetsV2/com_apple_MobileAsset_SoftwareUpdateDocumentation",
        "/var/MobileSoftwareUpdate/MobileAsset/AssetsV2/com_apple_MobileAsset_PSUSConfig_AutoAssetSetTargets",
        0
    };
    char path[512];
    int i;
    for (i = 0; dirs[i]; i++) {
        snprintf(path, sizeof(path), "%s%s", pfx, dirs[i]);
        rm_rf(path, 0);
    }
}

// ---- process helpers ----

static char g_self[1024];
static char g_jbroot[512];

extern int _NSGetExecutablePath(char *buf, unsigned int *bufsize);

static void init_paths(void) {
    unsigned int sz = sizeof(g_self);
    if (_NSGetExecutablePath(g_self, &sz) != 0) g_self[0] = 0;
    g_jbroot[0] = 0;
    char *hit = strstr(g_self, "/.jbroot-");
    if (hit) {
        char *p = hit + 1;
        while (*p && *p != '/') p++;
        ulong n = (ulong)(p - g_self);
        if (n < sizeof(g_jbroot) - 1) { strncpy(g_jbroot, g_self, n); g_jbroot[n] = 0; }
    }
}

static int find_tool(const char *name, char *out, ulong outsz) {
    char cand[1024];
    if (access(name, 1) == 0) { snprintf(out, outsz, "%s", name); return 1; }
    if (g_jbroot[0]) {
        snprintf(cand, sizeof(cand), "%s%s", g_jbroot, name);
        if (access(cand, 1) == 0) { snprintf(out, outsz, "%s", cand); return 1; }
    }
    return 0;
}

static void run_tool(const char *name, char *const argv[]) {
    char path[1024];
    int pid = 0;
    if (!find_tool(name, path, sizeof(path))) return;
    if (posix_spawn(&pid, path, 0, 0, argv, *_NSGetEnviron()) == 0 && pid > 0) {
        int st = 0;
        waitpid(pid, &st, 0);
    }
}

static void kill_daemons(void) {
    char *const k1[] = { (char *)"killall", (char *)"-9", (char *)"mobileassetd", 0 };
    char *const k2[] = { (char *)"killall", (char *)"-9", (char *)"softwareupdateservicesd", 0 };
    char *const k3[] = { (char *)"killall", (char *)"Preferences", 0 };
    run_tool("/usr/bin/killall", k1);
    run_tool("/usr/bin/killall", k2);
    run_tool("/usr/bin/killall", k3);
}

static void trigger_software_update_ui(void) {
    char *const u[] = { (char *)"uiopen", (char *)"--url",
                        (char *)"prefs:root=General&path=SOFTWARE_UPDATE_LINK", 0 };
    run_tool("/usr/bin/uiopen", u);
}

// ---- iCloud "Start Using iCloud" follow-up badge ----
//
// CoreFollowUp stores its pending items in a SQLite database. The follow-up is
// owned by AppleAccountUI (uuid com.apple.AAFollowUpIdentifier.StartUsing) and
// has nothing to do with OTA, but it also puts a "1" on the Settings icon. We
// drop that one item (and its notifications/actions) with libsqlite3, which
// ships in the dyld shared cache, then restart followupd and SpringBoard so the
// cached badge count is refreshed.

static void kill_by_name(const char *name) {
    char *const a[] = { (char *)"killall", (char *)"-9", (char *)name, 0 };
    run_tool("/usr/bin/killall", a);
}

static void respring_springboard(void) {
    char path[1024];
    if (find_tool("/usr/bin/sbreload", path, sizeof(path))) {
        char *const a[] = { (char *)"sbreload", 0 };
        run_tool("/usr/bin/sbreload", a);
    } else if (find_tool("/usr/bin/icli", path, sizeof(path))) {
        char *const a[] = { (char *)"icli", (char *)"sb", (char *)"respring", 0 };
        run_tool("/usr/bin/icli", a);
    } else {
        kill_by_name("SpringBoard");
    }
    sleep(3);
}

// Copy the database in-process: the spawned shell tools do not necessarily see
// the same /var view as this helper, while plain syscalls always do.
static void copy_file(const char *src, const char *dst) {
    int in = open(src, 0, 0);
    char buf[16384];
    if (in < 0) return;
    int out = open(dst, 0x601, 0644); // O_WRONLY|O_CREAT|O_TRUNC
    if (out < 0) { close(in); return; }
    for (;;) {
        long n = read(in, buf, sizeof(buf));
        if (n <= 0) break;
        long off = 0;
        while (off < n) {
            long w = write(out, buf + off, (ulong)(n - off));
            if (w <= 0) { n = -1; break; }
            off += w;
        }
        if (n < 0) break;
    }
    close(out);
    close(in);
    chown(dst, MOBILE_UID, MOBILE_UID);
    chmod(dst, 0644);
}

static void backup_followup_db(const char *dbpath) {
    char dst[1024];
    snprintf(dst, sizeof(dst), "%s.otadisabler.bak", dbpath);
    copy_file(dbpath, dst);
}

static int count_cb(void *arg, int ncol, char **vals, char **cols) {
    (void)cols;
    if (ncol > 0 && vals[0]) *(int *)arg = atoi(vals[0]);
    return 0;
}

static int exec_sql(const char *dbpath, const char *sql, int *out_count) {
    void *db = 0;
    int rc;
    if (sqlite3_open(dbpath, &db) != 0) {
        if (db) sqlite3_close(db);
        return -1;
    }
    sqlite3_busy_timeout(db, 1500);
    if (out_count) {
        *out_count = -1;
        rc = sqlite3_exec(db, sql, count_cb, out_count, 0);
    } else {
        rc = sqlite3_exec(db, sql, 0, 0, 0);
    }
    sqlite3_close(db);
    return rc;
}

static int count_icloud_followup(const char *dbpath) {
    int n = -1;
    if (exec_sql(dbpath,
                 "SELECT count(*) FROM items WHERE uuid='" ICLOUD_FOLLOWUP_UUID "';",
                 &n) != 0) {
        return -1;
    }
    return n;
}

// Returns 1 if an item was removed, 0 if nothing to do, -1 on error.
static int clear_icloud_followup(int verbose) {
    const char *pfx = root_prefix();
    char dbpath[512];
    int n = -1, attempt;

    snprintf(dbpath, sizeof(dbpath), "%s%s", pfx, FOLLOWUP_DB);
    if (access(dbpath, 0) != 0) {
        if (verbose) printf("iCloud follow-up : database not found\n");
        return 0;
    }
    if (count_icloud_followup(dbpath) <= 0) {
        if (verbose) printf("iCloud follow-up : not present\n");
        return 0;
    }

    // followupd keeps the database open and caches items in memory.
    kill_by_name("followupd");
    usleep(400000);
    backup_followup_db(dbpath);

    const char *sql =
        "BEGIN IMMEDIATE;"
        "DELETE FROM notifications WHERE item_id IN (SELECT id FROM items WHERE uuid='" ICLOUD_FOLLOWUP_UUID "');"
        "DELETE FROM actions WHERE item_id IN (SELECT id FROM items WHERE uuid='" ICLOUD_FOLLOWUP_UUID "');"
        "DELETE FROM items WHERE uuid='" ICLOUD_FOLLOWUP_UUID "';"
        "COMMIT;";

    for (attempt = 0; attempt < 3; attempt++) {
        n = exec_sql(dbpath, sql, 0);
        if (n == 0) break;
        kill_by_name("followupd");
        usleep(500000);
    }

    chown(dbpath, MOBILE_UID, MOBILE_UID);
    chmod(dbpath, 0644);

    kill_by_name("followupd");
    usleep(300000);
    if (n != 0) {
        if (verbose) printf("iCloud follow-up : database update failed (%d)\n", n);
        return -1;
    }
    if (verbose) printf("iCloud follow-up : removed\n");
    // SpringBoard caches the badge count; refresh it so the "1" disappears.
    respring_springboard();
    return 1;
}

static void do_apply(void) {
    fork_mobile_worker(0);
    apply_prefs_user();          // root domain
    clean_ota_assets();
    kill_daemons();
    clear_icloud_followup(0);
    sleep(1);
    trigger_software_update_ui();
    sleep(2);
}

static void do_restore(void) {
    fork_mobile_worker(1);
    restore_prefs_user();        // root domain
    clean_ota_assets();
    kill_daemons();
    sleep(1);
    trigger_software_update_ui();
    sleep(2);
}

static int do_status(void) {
    const char *pfx = root_prefix();
    char path[512];
    int root_ok;
    int icloud;

    root_ok = pref_equal_str(DOM_MOBILEASSET, kMobileAssetURLKeys[0], TVOS_URL);
    snprintf(path, sizeof(path), "%s%s", pfx, FOLLOWUP_DB);
    icloud = (access(path, 0) == 0) ? count_icloud_followup(path) : -1;

    printf("OTADisabler (iOS 27) status\n");
    printf("  root MobileAsset override : %s\n", root_ok ? "set (tvOS seed)" : "not set");
    printf("  blocking active (root)    : %s\n", root_ok ? "YES" : "no");
    printf("  scan cache key present    : %s\n", pref_has_key(DOM_SUSETTINGS, kScanKeys[0]) ? "yes" : "no");
    if (icloud < 0) printf("  iCloud follow-up badge    : unknown\n");
    else printf("  iCloud follow-up badge    : %s\n", icloud > 0 ? "present" : "cleared");
    return root_ok ? 0 : 1;
}

int main(int argc, char **argv) {
    // Never let libobjc abort the forked mobile worker.
    setenv("OBJC_DISABLE_INITIALIZE_FORK_SAFETY", "YES", 1);
    init_paths();
    if (argc < 2) {
        printf("usage: otadisablerctl apply|restore|clear-icloud-badge|status\n");
        return 2;
    }
    if (strcmp(argv[1], "apply") == 0) { do_apply(); printf("OTADisabler: applied\n"); return 0; }
    if (strcmp(argv[1], "restore") == 0) { do_restore(); printf("OTADisabler: restored\n"); return 0; }
    if (strcmp(argv[1], "clear-icloud-badge") == 0) {
        int r = clear_icloud_followup(1);
        return r < 0 ? 1 : 0;
    }
    if (strcmp(argv[1], "status") == 0) { return do_status(); }
    printf("usage: otadisablerctl apply|restore|clear-icloud-badge|status\n");
    return 2;
}
