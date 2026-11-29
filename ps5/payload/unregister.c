/* Akeno Gaming Hub - unregister payload, run by the console's ELF loader (127.0.0.1:9021).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Takes titles whose folders Akeno has already removed off the home screen, the way
 * ProsperoStore's file worker does it (GPL-3.0-or-later): the console's app-install service,
 * sceAppInstUtilInitialize + sceAppInstUtilAppUnInstall from libSceAppInstUtil, which the
 * public PS5 payload SDK also links in its install_app sample. A title may not load that
 * library on newer firmware (ProsperoStore: 0x80020063 on 12.70); a loader payload may.
 *
 * Request: /data/akeno/launch/unregister.txt, one item per line:
 *   AKENO-UNREGISTER 1 / <title ID>...
 * The payload refuses Akeno's own title (PPSA90410), malformed IDs and every title whose
 * folder still exists in one of the folders ShadowMountPlus scans, so it never removes a
 * title that is still installed. Each step is logged to /data/akeno/launch/unregister.log.
 */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_TITLES 32

int sceAppInstUtilInitialize(void);
int sceAppInstUtilAppUnInstall(const char *title_id);
int sceUserServiceInitialize(void *param);

static int valid_title_id(const char *id)
{
    if (strlen(id) != 9)
        return 0;
    for (int i = 0; i < 9; i++)
        if (i < 4 ? !(id[i] >= 'A' && id[i] <= 'Z') : !(id[i] >= '0' && id[i] <= '9'))
            return 0;
    return 1;
}

static int still_installed(const char *id)
{
    static const char *roots[] = {"/data/homebrew", "/mnt/ext0/homebrew", "/mnt/ext1/homebrew", "/mnt/usb0/homebrew",
                                  "/mnt/usb1/homebrew", "/mnt/usb2/homebrew", "/mnt/usb3/homebrew", "/mnt/usb4/homebrew",
                                  "/mnt/usb5/homebrew", "/mnt/usb6/homebrew", "/mnt/usb7/homebrew"};
    struct stat st;
    char path[96];
    for (unsigned i = 0; i < sizeof roots / sizeof roots[0]; i++)
    {
        snprintf(path, sizeof path, "%s/%s", roots[i], id);
        if (stat(path, &st) == 0)
            return 1;
    }
    return 0;
}

int main(void)
{
    const char *request = "/data/akeno/launch/unregister.txt";
    FILE *log = fopen("/data/akeno/launch/unregister.log", "w");
    FILE *input = fopen(request, "r");
    static char lines[MAX_TITLES + 1][32];
    int count = 0;
    while (input && count < MAX_TITLES + 1 && fgets(lines[count], sizeof lines[count], input))
    {
        lines[count][strcspn(lines[count], "\r\n")] = '\0';
        count++;
    }
    if (input)
        fclose(input);
    unlink(request); /* one request, one run */
    if (count < 2 || strcmp(lines[0], "AKENO-UNREGISTER 1") != 0)
    {
        if (log)
            fprintf(log, "no valid request in %s\n", request), fclose(log);
        return 1;
    }
    sceUserServiceInitialize(NULL);
    const int ready = sceAppInstUtilInitialize();
    if (log)
        fprintf(log, "sceAppInstUtilInitialize = 0x%08x\n", (unsigned)ready);
    int failures = 0;
    for (int i = 1; i < count; i++)
    {
        const char *id = lines[i];
        if (!valid_title_id(id) || strcmp(id, "PPSA90410") == 0 || still_installed(id))
        {
            if (log)
                fprintf(log, "%s: refused (malformed, Akeno itself or still installed)\n", id);
            failures++;
            continue;
        }
        const int result = ready < 0 ? ready : sceAppInstUtilAppUnInstall(id);
        if (log)
            fprintf(log, "%s: sceAppInstUtilAppUnInstall = 0x%08x\n", id, (unsigned)result);
        failures += result != 0;
    }
    if (log)
        fclose(log);
    return failures != 0;
}
