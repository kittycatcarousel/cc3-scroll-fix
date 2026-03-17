#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <windows.h>
#include <commdlg.h>

#define BACKUP_NAME "CC3.edge-scroll-backup.exe"
static const char APP_TITLE[] = "CC3 Scroll Fix - Version 1";
static const char SELECT_EXE_TEXT[] = "Select CC3.exe";

#define IDC_PATCH_BUTTON 1001
#define IDC_RESTORE_BUTTON 1002
#define IDC_BROWSE_BUTTON 1003
#define IDC_PATH_LABEL 1004
#define IDC_STATUS_LABEL 1005

#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#endif

/*
 * Overall edge-scroll strength.
 * Multiplies all speed scroll modes (1 + multiplier).
 * Probably should just leave as is since 0 is already
 * pretty fast on modern machines.
 *
 * Original game value: 4
 */
static const unsigned char MULTIPLIER_BIAS = 0x00;

/*
 * Speed curve.
 *
 * Each row represents the speed values used depending on the scroll speed
 * set in the game menu.
 * 
 *
 * Larger numbers scroll faster. Smaller numbers scroll slower.
 */
static const short TABLE_PATCHED_ROWS[3][10] = {
    {1, 1, 1, 1, 1, 1, 1, 1, 1, 1}, // Slow
    {1, 1, 1, 1, 1, 2, 2, 2, 2, 2}, // Medium
    {1, 1, 1, 2, 2, 2, 3, 3, 3, 3}, // Fast
};

typedef struct Patch {
    const char *name;
    long offset;
    const unsigned char *original;
    const unsigned char *patched;
    size_t size;
} Patch;

static const unsigned char MULTIPLIER_ORIGINAL[] = {
    /*
     * Original instruction bytes from GOG CC3.exe.
     * These are kept only for validation.
     */
    0x66, 0x8B, 0x4D, 0xFC, 0x66, 0x83, 0xC1, 0x04, 0x66, 0x89, 0x4D, 0xFC,
};

/* Generated instruction bytes built from MULTIPLIER_BIAS before patching the EXE. */
static unsigned char MULTIPLIER_PATCHED[sizeof(MULTIPLIER_ORIGINAL)];

/*
 * Original base edge-scroll table bytes from CC3.exe.
 * These are used only for validation.
 */
static const unsigned char TABLE_ORIGINAL[] = {
    0x08, 0x00, 0x08, 0x00, 0x10, 0x00, 0x10, 0x00, 0x10, 0x00,
    0x18, 0x00, 0x18, 0x00, 0x18, 0x00, 0x20, 0x00, 0x20, 0x00,
    0x08, 0x00, 0x08, 0x00, 0x10, 0x00, 0x10, 0x00, 0x18, 0x00,
    0x20, 0x00, 0x28, 0x00, 0x30, 0x00, 0x38, 0x00, 0x40, 0x00,
    0x10, 0x00, 0x18, 0x00, 0x20, 0x00, 0x28, 0x00, 0x30, 0x00,
    0x38, 0x00, 0x40, 0x00, 0x48, 0x00, 0x50, 0x00, 0x58, 0x00,
};

static unsigned char TABLE_PATCHED[sizeof(TABLE_ORIGINAL)];

static Patch PATCHES[] = {
    {"multiplier", 0x773D3, MULTIPLIER_ORIGINAL, MULTIPLIER_PATCHED, sizeof(MULTIPLIER_ORIGINAL)},
    {"step table", 0x164EE4, TABLE_ORIGINAL, TABLE_PATCHED, sizeof(TABLE_ORIGINAL)},
};

static const size_t PATCH_COUNT = sizeof(PATCHES) / sizeof(PATCHES[0]);
static unsigned char PATCH_BUFFER[sizeof(TABLE_ORIGINAL)];
static char LAST_MESSAGE[512];
static char EXE_PATH[MAX_PATH];
static char EXE_DIRECTORY[MAX_PATH];
static HWND PATH_LABEL = NULL;
static HWND STATUS_LABEL = NULL;

#define ACTION_OK 0
#define ACTION_ERROR 1
#define ACTION_CANCELLED 2

static void set_message(const char *format, ...) {
    va_list args;

    va_start(args, format);
    _vsnprintf(LAST_MESSAGE, sizeof(LAST_MESSAGE), format, args);
    va_end(args);
    LAST_MESSAGE[sizeof(LAST_MESSAGE) - 1] = '\0';
}

static int show_last_message(HWND window, UINT flags) {
    return MessageBoxA(window, LAST_MESSAGE, APP_TITLE, flags);
}

static const char *last_path_separator(const char *path) {
    const char *slash = strrchr(path, '\\');
    const char *slash2 = strrchr(path, '/');

    if (slash2 != NULL && (slash == NULL || slash2 > slash)) {
        return slash2;
    }

    return slash;
}

static void update_status(const char *message) {
    if (STATUS_LABEL != NULL) {
        SetWindowTextA(STATUS_LABEL, message);
    }
}

static void update_path_label(void) {
    if (PATH_LABEL != NULL) {
        if (EXE_PATH[0] != '\0') {
            SetWindowTextA(PATH_LABEL, EXE_PATH);
        } else {
            SetWindowTextA(PATH_LABEL, SELECT_EXE_TEXT);
        }
    }
}

static void initialize_patched_multiplier(void) {
    memcpy(MULTIPLIER_PATCHED, MULTIPLIER_ORIGINAL, sizeof(MULTIPLIER_ORIGINAL));
    MULTIPLIER_PATCHED[7] = MULTIPLIER_BIAS;
}

static void initialize_patched_table(void) {
    size_t row;
    size_t column;
    size_t index = 0;

    for (row = 0; row < 3; ++row) {
        for (column = 0; column < 10; ++column) {
            short value = TABLE_PATCHED_ROWS[row][column];
            TABLE_PATCHED[index++] = (unsigned char)(value & 0xFF);
            TABLE_PATCHED[index++] = (unsigned char)((value >> 8) & 0xFF);
        }
    }
}

static int file_exists(const char *path) {
    DWORD attrs = GetFileAttributesA(path);

    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

static const char *file_name_only(const char *path) {
    const char *last = last_path_separator(path);

    return last ? last + 1 : path;
}

static int build_backup_path(const char *exe_path, char *buffer, size_t size) {
    const char *last = last_path_separator(exe_path);
    size_t prefix_len;

    if (last == NULL) {
        _snprintf(buffer, size, "%s", BACKUP_NAME);
        buffer[size - 1] = '\0';

        return 1;
    }

    prefix_len = (size_t)(last - exe_path + 1);

    if (prefix_len + strlen(BACKUP_NAME) + 1 > size) {
        set_message("The game path is too long.");

        return 0;
    }

    memcpy(buffer, exe_path, prefix_len);
    buffer[prefix_len] = '\0';
    strcat(buffer, BACKUP_NAME);

    return 1;
}

static void build_default_exe_path(char *buffer, size_t size) {
    DWORD length = GetModuleFileNameA(NULL, EXE_DIRECTORY, (DWORD)sizeof(EXE_DIRECTORY));
    char *last_separator;

    if (length == 0 || length >= sizeof(EXE_DIRECTORY)) {
        EXE_DIRECTORY[0] = '\0';
        buffer[0] = '\0';

        return;
    }

    last_separator = (char *)last_path_separator(EXE_DIRECTORY);

    if (last_separator == NULL) {
        EXE_DIRECTORY[0] = '\0';
        buffer[0] = '\0';

        return;
    }

    last_separator[1] = '\0';
    _snprintf(buffer, size, "%sCC3.exe", EXE_DIRECTORY);
    buffer[size - 1] = '\0';

    if (!file_exists(buffer)) {
        buffer[0] = '\0';
    }
}

static int choose_exe_path(HWND window) {
    OPENFILENAMEA dialog;
    char selected_path[MAX_PATH];

    ZeroMemory(&dialog, sizeof(dialog));
    ZeroMemory(selected_path, sizeof(selected_path));

    if (EXE_PATH[0] != '\0') {
        _snprintf(selected_path, sizeof(selected_path), "%s", EXE_PATH);
        selected_path[sizeof(selected_path) - 1] = '\0';
    } else if (EXE_DIRECTORY[0] != '\0') {
        _snprintf(selected_path, sizeof(selected_path), "%sCC3.exe", EXE_DIRECTORY);
        selected_path[sizeof(selected_path) - 1] = '\0';
    }

    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrFilter = "Close Combat 3 executable (CC3.exe)\0CC3.exe\0Executable files (*.exe)\0*.exe\0All files (*.*)\0*.*\0";
    dialog.lpstrFile = selected_path;
    dialog.nMaxFile = sizeof(selected_path);
    dialog.lpstrTitle = SELECT_EXE_TEXT;
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    dialog.lpstrInitialDir = EXE_DIRECTORY[0] != '\0' ? EXE_DIRECTORY : NULL;

    if (!GetOpenFileNameA(&dialog)) {
        return 0;
    }

    _snprintf(EXE_PATH, sizeof(EXE_PATH), "%s", selected_path);
    EXE_PATH[sizeof(EXE_PATH) - 1] = '\0';
    update_path_label();

    return 1;
}

static int read_patch_bytes(const char *path, const Patch *patch, unsigned char *buffer) {
    FILE *handle = fopen(path, "rb");

    if (handle == NULL) {
        set_message("Could not open %s.", file_name_only(path));

        return 0;
    }
    if (fseek(handle, patch->offset, SEEK_SET) != 0 ||
        fread(buffer, 1, patch->size, handle) != patch->size) {
        fclose(handle);
        set_message("Could not read the game file.");

        return 0;
    }
    fclose(handle);

    return 1;
}

static int write_patch_bytes(const char *path, const Patch *patch, const unsigned char *data) {
    FILE *handle = fopen(path, "r+b");

    if (handle == NULL) {
        set_message("Could not update %s.", file_name_only(path));

        return 0;
    }
    if (fseek(handle, patch->offset, SEEK_SET) != 0 ||
        fwrite(data, 1, patch->size, handle) != patch->size) {
        fclose(handle);
        set_message("Could not update the game file.");

        return 0;
    }
    fclose(handle);

    return 1;
}

static int validate_backup(const char *backup_path) {
    size_t i;

    for (i = 0; i < PATCH_COUNT; ++i) {
        const Patch *patch = &PATCHES[i];

        if (!read_patch_bytes(backup_path, patch, PATCH_BUFFER)) {
            return 0;
        }
        if (memcmp(PATCH_BUFFER, patch->original, patch->size) != 0) {
            set_message("The backup file does not look like an original CC3.exe.");

            return 0;
        }
    }

    return 1;
}

static int ensure_backup(const char *exe_path, const char *backup_path) {
    if (file_exists(backup_path)) {
        return 1;
    }
    if (!CopyFileA(exe_path, backup_path, TRUE)) {
        set_message("Could not create a backup copy of %s.", file_name_only(exe_path));

        return 0;
    }

    return 1;
}

static int inspect_patch_state(const char *exe_path, size_t *original_count, size_t *patched_count) {
    size_t i;

    *original_count = 0;
    *patched_count = 0;

    for (i = 0; i < PATCH_COUNT; ++i) {
        const Patch *patch = &PATCHES[i];

        if (!read_patch_bytes(exe_path, patch, PATCH_BUFFER)) {
            return 0;
        }
        if (memcmp(PATCH_BUFFER, patch->original, patch->size) == 0) {
            (*original_count)++;
        }
        if (memcmp(PATCH_BUFFER, patch->patched, patch->size) == 0) {
            (*patched_count)++;
        }
    }

    return 1;
}

static int apply_patch_file(HWND window, const char *exe_path, const char *backup_path) {
    size_t original_count = 0;
    size_t patched_count = 0;
    int response;

    if (!ensure_backup(exe_path, backup_path)) {
        return ACTION_ERROR;
    }
    if (!validate_backup(backup_path)) {
        return ACTION_ERROR;
    }

    if (!inspect_patch_state(exe_path, &original_count, &patched_count)) {
        return ACTION_ERROR;
    }

    if (patched_count == PATCH_COUNT) {
        set_message("%s is already patched.", file_name_only(exe_path));

        return ACTION_OK;
    }

    if (original_count != PATCH_COUNT) {
        set_message("%s does not match the original bytes this fix expects. It may already be patched or modified. Apply this fix anyway?", file_name_only(exe_path));
        response = show_last_message(window, MB_YESNO | MB_ICONWARNING);

        if (response != IDYES) {
            set_message("Patch cancelled.");

            return ACTION_CANCELLED;
        }
    }

    {
        size_t i;

        for (i = 0; i < PATCH_COUNT; ++i) {
            if (!write_patch_bytes(exe_path, &PATCHES[i], PATCHES[i].patched)) {
                return ACTION_ERROR;
            }
        }
    }

    set_message("Patched %s.", file_name_only(exe_path));

    return ACTION_OK;
}

static int restore_file(const char *exe_path, const char *backup_path) {
    if (_stricmp(exe_path, backup_path) == 0) {
        set_message("The game file and backup file cannot be the same file.");

        return ACTION_ERROR;
    }
    if (!file_exists(backup_path)) {
        set_message("Backup not found: %s", file_name_only(backup_path));

        return ACTION_ERROR;
    }
    if (!validate_backup(backup_path)) {
        return ACTION_ERROR;
    }

    if (!CopyFileA(backup_path, exe_path, FALSE)) {
        set_message("Could not restore %s from the backup.", file_name_only(exe_path));

        return ACTION_ERROR;
    }

    set_message("Restored %s.", file_name_only(exe_path));

    return ACTION_OK;
}

static void run_action(HWND window, int restore) {
    char backup_path[MAX_PATH];
    int result;

    if (EXE_PATH[0] == '\0' || !file_exists(EXE_PATH)) {
        set_message("Select CC3.exe before using %s.", restore ? "Restore" : "Patch");
        update_status(LAST_MESSAGE);
        show_last_message(window, MB_OK | MB_ICONERROR);

        return;
    }

    if (!build_backup_path(EXE_PATH, backup_path, sizeof(backup_path))) {
        update_status(LAST_MESSAGE);
        show_last_message(window, MB_OK | MB_ICONERROR);

        return;
    }

    result = restore ? restore_file(EXE_PATH, backup_path) : apply_patch_file(window, EXE_PATH, backup_path);
    update_status(LAST_MESSAGE);

    if (result == ACTION_CANCELLED) {
        show_last_message(window, MB_OK | MB_ICONWARNING);

        return;
    }

    show_last_message(window, MB_OK | (result == ACTION_ERROR ? MB_ICONERROR : MB_ICONINFORMATION));
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
        case WM_CREATE:
            CreateWindowA("STATIC",
                          "Applies the edge-scroll fix to CC3.exe in this folder.",
                          WS_CHILD | WS_VISIBLE,
                          16,
                          16,
                          340,
                          20,
                          window,
                          NULL,
                          ((LPCREATESTRUCTA)lparam)->hInstance,
                          NULL);

            PATH_LABEL = CreateWindowA("STATIC",
                                       "",
                                       WS_CHILD | WS_VISIBLE,
                                       16,
                                       42,
                                       250,
                                       20,
                                       window,
                                       (HMENU)IDC_PATH_LABEL,
                                       ((LPCREATESTRUCTA)lparam)->hInstance,
                                       NULL);

            CreateWindowA("BUTTON",
                          "Browse...",
                          WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                          274,
                          38,
                          82,
                          26,
                          window,
                          (HMENU)IDC_BROWSE_BUTTON,
                          ((LPCREATESTRUCTA)lparam)->hInstance,
                          NULL);

            STATUS_LABEL = CreateWindowA("STATIC",
                                         EXE_PATH[0] != '\0' ? "Ready." : "CC3.exe was not found next to this tool.",
                                         WS_CHILD | WS_VISIBLE,
                                         16,
                                         72,
                                         340,
                                         20,
                                         window,
                                         (HMENU)IDC_STATUS_LABEL,
                                         ((LPCREATESTRUCTA)lparam)->hInstance,
                                         NULL);

            update_path_label();

            CreateWindowA("BUTTON",
                          "Patch",
                          WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                          16,
                          102,
                          100,
                          30,
                          window,
                          (HMENU)IDC_PATCH_BUTTON,
                          ((LPCREATESTRUCTA)lparam)->hInstance,
                          NULL);

            CreateWindowA("BUTTON",
                          "Restore",
                          WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                          128,
                          102,
                          100,
                          30,
                          window,
                          (HMENU)IDC_RESTORE_BUTTON,
                          ((LPCREATESTRUCTA)lparam)->hInstance,
                          NULL);

            CreateWindowA("STATIC",
                          "Note: Use the 'Slow' setting in the game menu, and increase to 'Medium' or 'Fast' if required.",
                          WS_CHILD | WS_VISIBLE,
                          16,
                          142,
                          340,
                          32,
                          window,
                          NULL,
                          ((LPCREATESTRUCTA)lparam)->hInstance,
                          NULL);

            return 0;

        case WM_COMMAND:
            switch (LOWORD(wparam)) {
                case IDC_BROWSE_BUTTON:
                    if (choose_exe_path(window)) {
                        set_message("Ready.");
                        update_status(LAST_MESSAGE);
                    }
                    return 0;

                case IDC_PATCH_BUTTON:
                    run_action(window, 0);

                    return 0;

                case IDC_RESTORE_BUTTON:
                    run_action(window, 1);

                    return 0;
            }

            break;

        case WM_DESTROY:
            PostQuitMessage(0);

            return 0;
    }

    return DefWindowProcA(window, message, wparam, lparam);
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous_instance, LPSTR command_line, int show_command) {
    WNDCLASSA window_class;
    HWND window;
    MSG message;

    (void)previous_instance;
    (void)command_line;

    initialize_patched_multiplier();
    initialize_patched_table();
    build_default_exe_path(EXE_PATH, sizeof(EXE_PATH));

    ZeroMemory(&window_class, sizeof(window_class));
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursor(NULL, IDC_ARROW);
    window_class.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    window_class.lpszClassName = "CC3ScrollFixWindow";

    if (!RegisterClassA(&window_class)) {
        set_message("Could not create the application window.");
        show_last_message(NULL, MB_OK | MB_ICONERROR);

        return 1;
    }

    window = CreateWindowA("CC3ScrollFixWindow",
                           APP_TITLE,
                           WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                           CW_USEDEFAULT,
                           CW_USEDEFAULT,
                           390,
                           220,
                           NULL,
                           NULL,
                           instance,
                           NULL);

    if (window == NULL) {
        set_message("Could not create the application window.");
        show_last_message(NULL, MB_OK | MB_ICONERROR);

        return 1;
    }

    ShowWindow(window, show_command);
    UpdateWindow(window);

    while (GetMessageA(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }

    return (int)message.wParam;
}
