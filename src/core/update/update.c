#define _GNU_SOURCE
#include "qyc.h"
#include "update.h"
#include <string.h>
#include <stdlib.h>
#include <limits.h>
#include <time.h>
static int jp;
#ifdef QYC_SIGNED_UPDATES
#include <sodium.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#define MAX_PACKAGE 134217728
#include "platform.inc"
#include "manifest.inc"
#include "transport.inc"
#include "install.inc"
#include "notice.inc"
#else
static int run_update(int command, int dev)
{
    (void)command;
    (void)dev;
    return 6;
}
#endif

int update_cli(int argc, char **argv, int (*japanese)(const char *))
{
    int command = 0, dev = 0, invalid = 0;
    jp = diagnostic_japanese;
#if defined(QYC_SIGNED_UPDATES) && defined(_WIN32)
    if (argc == 3 && !strcmp(argv[1], "--notice-stable")) return notice_child(argv[2]);
    if (argc == 5 && !strcmp(argv[1], "--finish-update"))
        return finish_windows(argv);
#endif
#if defined(QYC_SIGNED_UPDATES) && !defined(_WIN32)
    if (argc == 2 && !strcmp(argv[1], "--install-bundle")) return run_update(5, 0);
    if(argc==2 && !strcmp(argv[1],"--scheduled-update")) return run_update(4,0);
#endif
    for (int i = 1; i < argc; i++) {
        const char *s = argv[i];
        if (japanese(s))
            continue;
        if (!strcmp(s, "--")) {
            invalid = 1;
            break;
        }
        if (!strcmp(s, "-o") || !strcmp(s, "-I") || !strcmp(s, "--target")) {
            invalid = 1;
            i++;
            continue;
        }
        if (!strcmp(s, "--dev")) {
            dev++;
            continue;
        }
        int kind = !strcmp(s, "--check-update") ? 1
                   : !strcmp(s, "--update")     ? 2
                   : !strcmp(s, "--rollback")   ? 3
                                                : 0;
        if (!kind || command)
            invalid = 1;
        if (kind)
            command = kind;
    }
    if (!command && !dev)
        return -1;
    int rc = (!command || invalid || dev > 1 || (command == 3 && dev)) ? 1 : run_update(command, dev);
    const char *en[] = {
        "",
        "Use one of --check-update, --update or --rollback without compiler options.",
        "Could not retrieve release data. Check your connection and the release channel.",
        "Release verification failed. Check the installed files, signature, version and clock.",
        "Cannot update this installation. Check its location, ownership, permissions, free space and lock.",
        "Installation or recovery failed. Inspect .qyc-update before retrying.",
        "This build does not support updates or no previous version is available."};
    const char *ja[] = {
        "",
        "--check-update、--update、--rollback のいずれかを単独で指定してください。",
        "配布情報を取得できません。通信環境とリリースの公開状況を確認してください。",
        "検証に失敗しました。配布ファイル、署名、版、システム時刻を確認してください。",
        "更新できません。配置場所、所有者、書き込み権限、空き容量、ロックを確認してください。",
        "置換または復旧に失敗しました。.qyc-update を確認してください。",
        "このビルドは自動更新に対応していないか、復旧できる旧版がありません。"};
    if (rc)
        fprintf(stderr, "qyc: %s\n", jp ? ja[rc] : en[rc]);
    return rc;
}

void update_notice_after_success(void)
{
#ifdef QYC_SIGNED_UPDATES
    const char *ci=getenv("CI"), *off=getenv("QYNO_NO_UPDATE_CHECK");
    if(diagnostic_quiet||diagnostic_plain||diagnostic_json||(ci&&*ci&&strcmp(ci,"0")&&strcmp(ci,"false"))||
       (off&&!strcmp(off,"1"))||!interactive()||sodium_init()<0||!init_root(0))return;
    if(exists(".qyc-update")&&(!local_file(".qyc-update",1)||exists(JOURNAL)))return;
    if(exists(META)||exists("manifest.json")||exists("manifest.sig")){
        if(!current_record(1)||!build_matches(&installed.release))return;
    }else{
        Release *r=&installed.release;
        r->dev=QYC_CHANNEL_DEV;
        r->sequence=QYC_SEQUENCE;
        if(!version_parts(QYC_RELEASE_VERSION,r->parts,r->dev))return;
    }
    notice_run();
#endif
}
