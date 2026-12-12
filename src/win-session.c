#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static wchar_t *environment(const wchar_t *name)
{
    DWORD size = GetEnvironmentVariableW(name, NULL, 0);
    if (!size)
        return NULL;

    wchar_t *value = calloc(size, sizeof(*value));
    if (value && GetEnvironmentVariableW(name, value, size))
        return value;
    free(value);
    return NULL;
}

static void log_status(const wchar_t *text, DWORD code)
{
    wchar_t *path = environment(L"VERMEER_REPORT");
    if (path) {
        FILE *log = _wfopen(path, L"a, ccs=UTF-8");
        if (log) {
            fwprintf(log, L"%ls (%lu)\n", text, (unsigned long)code);
            fclose(log);
        }
        free(path);
    }
    fwprintf(stderr, L"%ls (%lu)\n", text, (unsigned long)code);
}

static HANDLE launch(const wchar_t *exe, const wchar_t *arguments,
                     const wchar_t *directory, HANDLE job)
{
    size_t capacity = wcslen(exe) + wcslen(arguments) + 5;
    wchar_t *command = calloc(capacity, sizeof(*command));
    if (!command)
        return NULL;
    swprintf(command, capacity, L"\"%ls\" %ls", exe, arguments);

    STARTUPINFOW startup = { .cb = sizeof(startup) };
    PROCESS_INFORMATION process;
    BOOL ok = CreateProcessW(exe, command, NULL, NULL, TRUE,
                             job ? CREATE_SUSPENDED : 0, NULL, directory,
                             &startup, &process);
    free(command);
    if (!ok) {
        log_status(exe, GetLastError());
        return NULL;
    }

    if (job) {
        if (!AssignProcessToJobObject(job, process.hProcess)) {
            DWORD error = GetLastError();
            TerminateProcess(process.hProcess, error);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            log_status(L"Could not attach Windows process to the session", error);
            return NULL;
        }
        ResumeThread(process.hThread);
    }
    CloseHandle(process.hThread);
    return process.hProcess;
}

static DWORD finish(HANDLE process)
{
    DWORD code = 1;
    WaitForSingleObject(process, INFINITE);
    GetExitCodeProcess(process, &code);
    CloseHandle(process);
    return code;
}

static LSTATUS set_windows_version(const wchar_t *exe, const wchar_t *version)
{
    static const wchar_t prefix[] = L"Software\\Wine\\AppDefaults\\";
    const wchar_t *filename = wcsrchr(exe, L'\\');
    filename = filename ? filename + 1 : exe;
    const size_t length = ARRAYSIZE(prefix) + wcslen(filename);
    wchar_t *keyname = calloc(length, sizeof(*keyname));
    if (!keyname)
        return ERROR_OUTOFMEMORY;
    swprintf(keyname, length, L"%ls%ls", prefix, filename);

    HKEY key;
    LSTATUS status;
    if (!wcscmp(version, L"default")) {
        status = RegOpenKeyExW(HKEY_CURRENT_USER, keyname, 0, KEY_SET_VALUE, &key);
        if (status == ERROR_SUCCESS) {
            status = RegDeleteValueW(key, L"Version");
            RegCloseKey(key);
        }
        if (status == ERROR_FILE_NOT_FOUND)
            status = ERROR_SUCCESS;
    } else {
        status = RegCreateKeyExW(HKEY_CURRENT_USER, keyname, 0, NULL, 0,
                                 KEY_SET_VALUE, NULL, &key, NULL);
        if (status == ERROR_SUCCESS) {
            DWORD size = (wcslen(version) + 1) * sizeof(*version);
            status = RegSetValueExW(key, L"Version", 0, REG_SZ, (const BYTE *)version, size);
            RegCloseKey(key);
        }
    }
    free(keyname);
    return status;
}

static DWORD run_programs(void)
{
    HANDLE job = CreateJobObjectW(NULL, NULL);
    if (!job)
        return GetLastError();

    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                &limits, sizeof(limits))) {
        DWORD error = GetLastError();
        CloseHandle(job);
        return error;
    }

    wchar_t *game = environment(L"VERMEER_GAME");
    wchar_t *args = environment(L"VERMEER_ARGUMENTS");
    wchar_t *cwd = environment(L"VERMEER_WORKING_DIR");
    wchar_t *steam = environment(L"VERMEER_STEAM");
    wchar_t *steam_args = environment(L"VERMEER_STEAM_ARGS");
    wchar_t *version = environment(L"VERMEER_WINDOWS_VERSION");
    HANDLE steam_process = NULL;
    DWORD result = 1;

    if (game && version) {
        LSTATUS status = set_windows_version(game, version);
        if (status != ERROR_SUCCESS) {
            log_status(L"Could not set Windows version for the application", status);
            goto done;
        }
    }

    if (steam) {
        wchar_t steam_directory[32768];
        wchar_t *filename = NULL;
        DWORD length = GetFullPathNameW(steam, ARRAYSIZE(steam_directory),
                                        steam_directory, &filename);
        if (length && length < ARRAYSIZE(steam_directory) && filename)
            *filename = L'\0';
        else
            filename = NULL;
        steam_process = launch(steam, steam_args ? steam_args : L"",
                               filename ? steam_directory : NULL, job);
        if (!steam_process)
            goto done;
        log_status(L"Windows Steam started in this prefix", 0);
    }

    if (game) {
        if (steam_process)
            WaitForInputIdle(steam_process, 15000);

        HANDLE game_process = launch(game, args ? args : L"", cwd, job);
        if (game_process) {
            log_status(L"Windows application started", 0);
            result = finish(game_process);
            log_status(L"Windows application exited", result);
        }
    } else if (steam_process) {
        result = finish(steam_process);
        steam_process = NULL;
        log_status(L"Windows Steam launcher exited", result);
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION accounting;
        while (QueryInformationJobObject(job, JobObjectBasicAccountingInformation,
                                         &accounting, sizeof(accounting), NULL) &&
               accounting.ActiveProcesses)
            Sleep(250);
    }

done:
    if (steam_process)
        CloseHandle(steam_process);
    CloseHandle(job);
    free(version);
    free(steam_args);
    free(steam);
    free(cwd);
    free(args);
    free(game);
    return result;
}

int wmain(int argc, wchar_t **argv)
{
    wchar_t *desktop = environment(L"VERMEER_DESKTOP");
    wchar_t *event_name = environment(L"VERMEER_EVENT");
    BOOL child = argc > 1 && !wcscmp(argv[1], L"--desktop-child");
    wchar_t started_name[128];
    if (event_name)
        swprintf(started_name, ARRAYSIZE(started_name), L"%ls-started", event_name);

    if (!desktop || child) {
        if (child && event_name) {
            HANDLE started = OpenEventW(EVENT_MODIFY_STATE, FALSE, started_name);
            if (started) {
                SetEvent(started);
                CloseHandle(started);
            }
        }
        DWORD result = run_programs();
        if (child && event_name) {
            HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, event_name);
            if (event) {
                SetEvent(event);
                CloseHandle(event);
            }
        }
        free(desktop);
        free(event_name);
        return (int)result;
    }

    HANDLE event = event_name ? CreateEventW(NULL, TRUE, FALSE, event_name) : NULL;
    HANDLE started = event_name ? CreateEventW(NULL, TRUE, FALSE, started_name) : NULL;
    wchar_t helper[32768];
    wchar_t command[33100];
    DWORD length = GetModuleFileNameW(NULL, helper, ARRAYSIZE(helper));
    if (!event || !started || !length || length >= ARRAYSIZE(helper)) {
        log_status(L"Could not initialize Wine virtual desktop", GetLastError());
        if (event)
            CloseHandle(event);
        if (started)
            CloseHandle(started);
        free(desktop);
        free(event_name);
        return 1;
    }
    swprintf(command, ARRAYSIZE(command), L"/desktop=%ls \"%ls\" --desktop-child",
             desktop, helper);
    HANDLE explorer = launch(L"C:\\windows\\explorer.exe", command, NULL, NULL);
    if (explorer) {
        if (WaitForSingleObject(started, 15000) == WAIT_OBJECT_0) {
            WaitForSingleObject(event, INFINITE);
            TerminateProcess(explorer, 0);
        } else {
            log_status(L"Wine virtual desktop did not start its application", 1);
            TerminateProcess(explorer, 1);
        }
        CloseHandle(explorer);
    }
    CloseHandle(started);
    CloseHandle(event);
    free(desktop);
    free(event_name);
    return explorer ? 0 : 1;
}
