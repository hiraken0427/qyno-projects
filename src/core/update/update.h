#pragma once
#ifndef QYC_RELEASE_VERSION
#define QYC_RELEASE_VERSION QYC_VERSION
#endif
int update_cli(int argc, char **argv, int (*japanese)(const char *));
void update_notice_after_success(void);
