/* No arbitrary source/destination pair is accepted. The helper runs from
 * .qyc-update/replace.exe and can only complete a signed local journal. */
static int handoff(void)
{
    if (!verified_copy(CURRENT, HELPER, &installed.release, 1))
        return 5;
    WCHAR file[4096], cmd[4400];
    if (!wpath(file, HELPER))
        return 4;
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    HANDLE parent = NULL, ready = CreateEventW(&sa, TRUE, FALSE, NULL);
    if (!ready ||
        !DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &parent, SYNCHRONIZE,
                         TRUE, 0) ||
        !SetHandleInformation(lock_handle, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT))
        return 5;
    HANDLE handles[] = {parent, lock_handle, ready};
    STARTUPINFOEXW si = {0};
    si.StartupInfo.cb = sizeof(si);
    SIZE_T bytes = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &bytes);
    si.lpAttributeList = malloc(bytes);
    if (!si.lpAttributeList || !InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &bytes) ||
        !UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles,
                                   sizeof(handles), NULL, NULL))
        return 5;
    PROCESS_INFORMATION pi = {0};
    swprintf(cmd, 4400, L"\"%ls\" --finish-update %llu %llu %llu", file,
             (unsigned long long)(uintptr_t)parent, (unsigned long long)(uintptr_t)lock_handle,
             (unsigned long long)(uintptr_t)ready);
    int ok = CreateProcessW(file, cmd, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                            &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    free(si.lpAttributeList);
    if (!ok)
        return 5;
    ok = WaitForSingleObject(ready, 10000) == WAIT_OBJECT_0;
    CloseHandle(parent);
    CloseHandle(ready);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (!ok)
        return 5;
    puts(jp ? "更新を予約しました。qyc の終了後に置き換えます。"
            : "Update scheduled. Waiting for qyc to exit.");
    return 0;
}
static int finish_windows(char **argv)
{
    HANDLE parent = (HANDLE)(uintptr_t)strtoull(argv[2], NULL, 10);
    lock_handle = (HANDLE)(uintptr_t)strtoull(argv[3], NULL, 10);
    HANDLE ready = (HANDLE)(uintptr_t)strtoull(argv[4], NULL, 10);
    if (sodium_init() < 0 || !init_root(1) || !local_file(".qyc-update", 1) ||
        GetFileType(lock_handle) != FILE_TYPE_DISK || !load_record(OLD_RECORD, &installed) ||
        !build_matches(&installed.release) || !check_file(HELPER, &installed.release) ||
        !check_file(CURRENT, &installed.release) || WaitForSingleObject(parent, 0) != WAIT_TIMEOUT ||
        !SetEvent(ready))
        return 5;
    if (WaitForSingleObject(parent, 30000) != WAIT_OBJECT_0)
        return 5;
    CloseHandle(parent);
    CloseHandle(ready);
    int rc = resume_install(1);
    if (rc)
        save(COMPLETE, "failed", 6);
    return rc;
}
