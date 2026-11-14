/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <eez/conf-internal.h>


#include <bb3/firmware.h>

#include <string.h>
#include <stdlib.h>

#include <bb3/system.h>
#include <bb3/scripting/scripting.h>
#include <bb3/scripting/plugins.h>

#include <eez/gui/gui.h>
#include <eez/gui/widgets/containers/container.h>

#include <bb3/ethernet_scpi.h>
#include <bb3/storage/storage.h>
#include <bb3/persist_conf.h>
#include <bb3/datetime.h>
#include <bb3/event_queue.h>
#include <bb3/storage/file_transfer.h>
#include <bb3/dlog/dlog_view.h>

#include <bb3/scpi/scpi.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/animations.h>
#include <bb3/gui/file_manager.h>
#include <bb3/gui/keypad.h>

#include <bb3/storage/file.h>
#include <bb3/storage/buffered_file.h>

#include <eez/gui/image.h>

#include <bb3/libs/image/image.h>

#include <bb3/gui/document.h>
#include <bb3/gui/icon_fonts.h>

using namespace eez::gui;

namespace eez {
namespace gui {
namespace file_manager {

static const size_t MAX_FILE_DESCRIPTION_LENGTH = 80;

static State g_state;
static uint32_t g_loadingStartTickCount;

static char g_currentDirectory[MAX_PATH_LENGTH + 1];

struct FileItem {
    FileType type;
    const char *name;
    // the scripts view shows the names without the extension, this is the
    // extension (".app", ".py"), nullptr in the other views
    const char *extension;
    uint32_t size;
    uint32_t dateTime;
    const char *description;
};

// the loaded directory: the file items from the start, their names from the end
static const uint32_t FILE_MANAGER_MEMORY_SIZE = 256 * 1024;
alignas(8) static uint8_t FILE_MANAGER_MEMORY[FILE_MANAGER_MEMORY_SIZE];
static uint8_t *g_frontBufferPosition;
static uint8_t *g_backBufferPosition;

static uint32_t g_filesCount;
static uint32_t g_filesStartPosition;
static uint32_t g_savedFilesStartPosition;

static int32_t g_selectedFileIndex = -1;

static uint32_t g_imageLoadStartTime;
static ImageDecodeResult g_imageLoadResult;
static Image g_openedImage;

static bool g_fileBrowserMode;
static DialogType g_dialogType;
static const char *g_fileBrowserTitle;
static FileType g_fileBrowserFileType;
static bool (*g_fileBrowserFileTypeFilter)(FileType type);
static bool (*g_fileBrowserNameFilter)(const char *fileName);
static void (*g_fileBrowserOnFileSelected)(const char *filePath);

static ListViewOption g_rootDirectoryListViewOption = LIST_VIEW_LARGE_ICONS;
static ListViewOption g_scriptsDirectoryListViewOption = LIST_VIEW_SCRIPTS;

bool makeAbsolutePath(const char *relativePath, char *dest) {
    if (2 + strlen(g_currentDirectory) + (relativePath ? 1 + strlen(relativePath) : 0) > MAX_PATH_LENGTH) {
        return false;
    }

	stringCopy(dest, MAX_PATH_LENGTH, g_currentDirectory);

    if (relativePath) {
    	stringAppendString(dest, MAX_PATH_LENGTH, "/");
    	stringAppendString(dest, MAX_PATH_LENGTH, relativePath);
    }
    return true;
}

// The description of a script in the Scripts view: the text of its first
// comment line that has text, without the "#" and the spaces around it. The
// "#" lines without text before it (e.g. the first line of a license header)
// are skipped. Empty if the file doesn't start with a comment.
static void readScriptDescription(storage::BufferedFileRead &file, char *description, size_t size) {
    description[0] = 0;

    storage::matchZeroOrMoreSpaces(file);
    while (file.peek() == '#') {
        file.read();

        // the rest of the line
        size_t length = 0;
        int c;
        while ((c = file.peek()) != -1 && c != '\n') {
            file.read();
            if (length + 1 < size) {
                description[length++] = (char)c;
            }
        }
        description[length] = 0;

        // without the spaces around it (and the '\r' of a CRLF line end)
        auto isSpace = [](char ch) { return ch == ' ' || ch == '\t' || ch == '\r'; };
        while (length > 0 && isSpace(description[length - 1])) {
            description[--length] = 0;
        }
        size_t start = 0;
        while (start < length && isSpace(description[start])) {
            start++;
        }
        if (start < length) {
            memmove(description, description + start, length - start + 1);
            return;
        }

        // the next line
        description[0] = 0;
        storage::matchZeroOrMoreSpaces(file);
    }
}

void catalogCallback(void *param, const storage::CatalogEntry &entry) {
    const char *name = entry.name;
    FileType type = entry.type;

    // hidden
    if (name[0] == '.') {
        return;
    }

    if (g_fileBrowserMode) {
        if (type != FILE_TYPE_DIRECTORY) {
            if (!(g_fileBrowserFileTypeFilter ? g_fileBrowserFileTypeFilter(type) : type == g_fileBrowserFileType)) {
                return;
            }
        }
    }

    if (g_fileBrowserMode && g_fileBrowserNameFilter) {
        if (!g_fileBrowserNameFilter(name)) {
            return;
        }
    }

    char fileNameWithoutExtension[MAX_PATH_LENGTH + 1];
    const char *extension = nullptr;

    char description[MAX_FILE_DESCRIPTION_LENGTH + 1];
    size_t descriptionLen = 0;
    size_t descriptionLenWithPadding = 0;

    if (isScriptsDirectory() && (getListViewOption() == LIST_VIEW_SCRIPTS || getListViewOption() == LIST_VIEW_LARGE_ICONS)) {
        // the apps and the scripts a plugin runs
        if (type != FILE_TYPE_APP && !scripting::findPlugin(name)) {
            return;
        }

        description[0] = 0;

        if (getListViewOption() == LIST_VIEW_SCRIPTS) {
            char filePath[MAX_PATH_LENGTH + 1];
            if (makeAbsolutePath(name, filePath)) {
                storage::File file;
                if (file.open(filePath, storage::File::MODE_READ)) {
                    storage::BufferedFileRead bufferedFile(file);
                    readScriptDescription(bufferedFile, description, sizeof(description));
                    file.close();
                }
            }
        }

        descriptionLen = strlen(description);
        descriptionLenWithPadding = descriptionLen;
        if (descriptionLenWithPadding > 0) {
            descriptionLenWithPadding = 4 * ((descriptionLenWithPadding + 1 + 3) / 4);
        }

        const char *str = strrchr(name, '.');
        if (str) {
            auto n = str - name;
            memcpy(fileNameWithoutExtension, name, n);
            fileNameWithoutExtension[n] = 0;
            name = fileNameWithoutExtension;
            extension = str;
        }
    }

    // the name and the extension after it
    size_t nameLen = strlen(name);
    size_t extensionLen = extension ? strlen(extension) : 0;
    size_t nameLenWithPadding = 4 * ((nameLen + 1 + (extension ? extensionLen + 1 : 0) + 3) / 4);

    if (g_frontBufferPosition + sizeof(FileItem) > g_backBufferPosition - nameLenWithPadding - descriptionLenWithPadding) {
        return;
    }

    auto fileItem = (FileItem *)g_frontBufferPosition;
    g_frontBufferPosition += sizeof(FileItem);

    fileItem->type = type;

    g_backBufferPosition -= nameLenWithPadding;
    stringCopy((char *)g_backBufferPosition, nameLen + 1, name);
    fileItem->name = (const char *)g_backBufferPosition;
    if (extension) {
        char *extensionCopy = (char *)g_backBufferPosition + nameLen + 1;
        stringCopy(extensionCopy, extensionLen + 1, extension);
        fileItem->extension = extensionCopy;
    } else {
        fileItem->extension = nullptr;
    }

    if (descriptionLenWithPadding > 0) {
        g_backBufferPosition -= descriptionLenWithPadding;
        stringCopy((char *)g_backBufferPosition, descriptionLen + 1, description);
        fileItem->description = (const char *)g_backBufferPosition;
    } else {
        fileItem->description = nullptr;
    }

    fileItem->size = (uint32_t)entry.size;
    fileItem->dateTime = entry.modifiedTime;

    g_filesCount++;
}

RootDirectoryType getRootDirectoryType(FileItem *item) {
	if (strcmp(item->name, "Scripts") == 0) {
		return ROOT_DIRECTORY_TYPE_SCRIPTS;
	}
	if (strcmp(item->name, "Screenshots") == 0) {
		return ROOT_DIRECTORY_TYPE_SCREENSHOTS;
	}
	if (strcmp(item->name, "Recordings") == 0) {
		return ROOT_DIRECTORY_TYPE_RECORDINGS;
	}
	if (strcmp(item->name, "Lists") == 0) {
		return ROOT_DIRECTORY_TYPE_LISTS;
	}
	if (strcmp(item->name, "Profiles") == 0) {
		return ROOT_DIRECTORY_TYPE_PROFILES;
	}
	if (strcmp(item->name, "Logs") == 0) {
		return ROOT_DIRECTORY_TYPE_LOGS;
	}
	if (strcmp(item->name, "Updates") == 0) {
		return ROOT_DIRECTORY_TYPE_UPDATES;
	}
	return ROOT_DIRECTORY_TYPE_NONE;
}

// a difference of two uint32_t values doesn't fit in an int (sizes above 2 GB)
static int compareUnsigned(uint32_t a, uint32_t b) {
    return a < b ? -1 : a > b ? 1 : 0;
}

int compareFunc(const void *p1, const void *p2, SortFilesOption sortFilesOption) {
    FileItem *item1 = (FileItem *)p1;
    FileItem *item2 = (FileItem *)p2;

    if (getListViewOption() == LIST_VIEW_LARGE_ICONS) {
        // directories before files, both in the sort order of the sort option
        if (item1->type == FILE_TYPE_DIRECTORY && item2->type != FILE_TYPE_DIRECTORY) {
            return -1;
        }
        if (item1->type != FILE_TYPE_DIRECTORY && item2->type == FILE_TYPE_DIRECTORY) {
            return 1;
        }
    }

    if (isScriptsDirectory() && (getListViewOption() == LIST_VIEW_SCRIPTS || getListViewOption() == LIST_VIEW_LARGE_ICONS)) {
        sortFilesOption = SORT_FILES_BY_NAME_ASC;
    }

    if (sortFilesOption == SORT_FILES_BY_NAME_ASC) {
        return strcicmp(item1->name, item2->name);
    } else if (sortFilesOption == SORT_FILES_BY_NAME_DESC) {
        return -strcicmp(item1->name, item2->name);
    } else if (sortFilesOption == SORT_FILES_BY_SIZE_ASC) {
        return compareUnsigned(item1->size, item2->size);
    } else if (sortFilesOption == SORT_FILES_BY_SIZE_DESC) {
        return compareUnsigned(item2->size, item1->size);
    } else if (sortFilesOption == SORT_FILES_BY_TIME_ASC) {
        return compareUnsigned(item1->dateTime, item2->dateTime);
    } else {
        return compareUnsigned(item2->dateTime, item1->dateTime);
    }
} 

int compareFunc(const void *p1, const void *p2) {
    int result = compareFunc(p1, p2, persist_conf::devConf.sortFilesOption);
    if (result != 0) {
        return result;
    }

    if (persist_conf::devConf.sortFilesOption == SORT_FILES_BY_NAME_ASC || persist_conf::devConf.sortFilesOption == SORT_FILES_BY_NAME_DESC) {
        int result = compareFunc(p1, p2, SORT_FILES_BY_SIZE_ASC);
        if (result != 0) {
            return result;
        }
        return compareFunc(p1, p2, SORT_FILES_BY_TIME_ASC);
    } else if (persist_conf::devConf.sortFilesOption == SORT_FILES_BY_SIZE_ASC || persist_conf::devConf.sortFilesOption == SORT_FILES_BY_SIZE_DESC) {
        int result = compareFunc(p1, p2, SORT_FILES_BY_NAME_ASC);
        if (result != 0) {
            return result;
        }
        return compareFunc(p1, p2, SORT_FILES_BY_TIME_ASC);
    } else {
        int result = compareFunc(p1, p2, SORT_FILES_BY_NAME_ASC);
        if (result != 0) {
            return result;
        }
        return compareFunc(p1, p2, SORT_FILES_BY_SIZE_ASC);
    }

} 

void sort() {
    qsort(FILE_MANAGER_MEMORY, g_filesCount, sizeof(FileItem), compareFunc);
}

void loadDirectory() {
    if (g_state == STATE_LOADING) {
        return;
    }

    g_state = STATE_LOADING;
    g_filesCount = 0;
    g_selectedFileIndex = -1;
    g_savedFilesStartPosition = g_filesStartPosition;
    g_filesStartPosition = 0;
    g_loadingStartTickCount = millis();

    if (!isBackgroundThread()) {
        using namespace scpi;
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_FILE_MANAGER_LOAD_DIRECTORY);
    } else {
        doLoadDirectory();
    }
}

void doLoadDirectory() {
    if (g_state != STATE_LOADING) {
        return;
    }

    g_frontBufferPosition = FILE_MANAGER_MEMORY;
    g_backBufferPosition = FILE_MANAGER_MEMORY + FILE_MANAGER_MEMORY_SIZE;

    int numFiles;
    int err;

    static char g_loadDirectoryPath[MAX_PATH_LENGTH + 1];
    if (makeAbsolutePath(nullptr, g_loadDirectoryPath) && storage::catalog(g_loadDirectoryPath, nullptr, catalogCallback, &numFiles, &err)) {
        sort();
        setFilesStartPosition(g_savedFilesStartPosition);
        g_state = STATE_READY;
    } else {
        g_state = STATE_NOT_PRESENT;
    }
}

ListViewOption getListViewOption() {
    if (g_fileBrowserMode) {
        return LIST_VIEW_DETAILS;
    }
    if (isRootDirectory()) {
        return g_rootDirectoryListViewOption;
    }
    if (isScriptsDirectory()) {
        return g_scriptsDirectoryListViewOption;
    }
    return LIST_VIEW_DETAILS;
}

int getListViewLayout() {
    if (getListViewOption() == LIST_VIEW_LARGE_ICONS) {
        return PAGE_ID_FILE_MANAGER_LARGE_ICONS_VIEW;
    }
    if (getListViewOption() == LIST_VIEW_SCRIPTS) {
        return PAGE_ID_FILE_MANAGER_SCRIPTS_ALTER_VIEW;
    }
    return PAGE_ID_FILE_MANAGER_DETAILS_VIEW;
}

void toggleListViewOption() {
    if (isRootDirectory()) {
        if (g_rootDirectoryListViewOption == LIST_VIEW_DETAILS) {
            g_rootDirectoryListViewOption = LIST_VIEW_LARGE_ICONS;
        } else {
            g_rootDirectoryListViewOption = LIST_VIEW_DETAILS;
        }
    } else {
        if (g_scriptsDirectoryListViewOption == LIST_VIEW_DETAILS) {
            g_scriptsDirectoryListViewOption = LIST_VIEW_SCRIPTS;
        } else {
            g_scriptsDirectoryListViewOption = LIST_VIEW_DETAILS;
        }
    }

    loadDirectory();
}

SortFilesOption getSortFilesOption() {
    return persist_conf::devConf.sortFilesOption;
}

void setSortFilesOption(SortFilesOption sortFilesOption) {
    persist_conf::setSortFilesOption(sortFilesOption);

    sort();

    g_filesStartPosition = 0;

    if (!g_fileBrowserMode) {
        g_selectedFileIndex = -1;
    }
}

void getCurrentDirectoryTitle(char *text, int count) {
    stringCopy(text, count, *g_currentDirectory == 0 ? "/<Root directory>" : g_currentDirectory);
}

static FileItem *getFileItem(uint32_t fileIndex) {
    if (g_state != STATE_READY) {
        return nullptr;
    }

    if (fileIndex >= g_filesCount) {
        return nullptr;
    }

    return (FileItem *)(FILE_MANAGER_MEMORY + fileIndex * sizeof(FileItem));
}

State getState() {
    if (g_state == STATE_STARTING) {
        loadDirectory();
        return STATE_STARTING;
    }

    if (g_state == STATE_LOADING) {
        if (millis() - g_loadingStartTickCount < 1000) {
            return STATE_STARTING; // during 1st second of loading
        }
        return STATE_LOADING;
    }
    
    return g_state;
}

static bool hasParent() {
    return !isRootDirectory();
}

bool isRootDirectory() {
    return g_currentDirectory[0] == 0 || strcmp(g_currentDirectory, "/") == 0;
}

bool isScriptsDirectory() {
    return strcmp(g_currentDirectory, SCRIPTS_DIR) == 0;
}

static void animateLoadDirectory() {
    // the file manager page is the display, the file browser (the page
    // file_browser at 16, 30, 766 x 420) is a dialog over the page that opened it
    static const Rect g_rectManager = { 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT };
    static const Rect g_rectBrowser = { 17, 30, 767, 420 };

    animateFadeOutFadeIn(g_fileBrowserMode ? g_rectBrowser : g_rectManager);
}

static void goToParent() {
    if (g_state != STATE_READY && g_state != STATE_NOT_PRESENT) {
        return;
    }

    if (!isRootDirectory()) {
        char *p = g_currentDirectory + strlen(g_currentDirectory);

        while (p != g_currentDirectory && *p != '/') {
            p--;
        }

        *p = 0;
    }

    g_filesStartPosition = 0;
    loadDirectory();
    animateLoadDirectory();
}

uint32_t getFilesCount() {
    return (g_filesCount + getFilesPositionIncrement() - 1) / getFilesPositionIncrement() * getFilesPositionIncrement();
}

uint32_t getFilesStartPosition() {
    return g_filesStartPosition;
}

void setFilesStartPosition(uint32_t position) {
    g_filesStartPosition = (position + getFilesPositionIncrement() - 1) / getFilesPositionIncrement() * getFilesPositionIncrement();
    if (g_filesStartPosition + getFilesPageSize() > getFilesCount()) {
        if (getFilesCount() > getFilesPageSize()) {
            g_filesStartPosition = getFilesCount() - getFilesPageSize();
        } else {
            g_filesStartPosition = 0;
        }
    }

    if (!g_fileBrowserMode) {
        g_selectedFileIndex = -1;
    }
}

static const int NUM_COLUMNS_IN_LARGE_ICONS_VIEW = 4;
static const int NUM_ROWS_IN_LARGE_ICONS_VIEW = 2;

static const int NUM_COLUMNS_IN_SCRIPTS_ALTER_VIEW = 2;
static const int NUM_ROWS_IN_SCRIPTS_ALTER_VIEW = 3;

uint32_t getFilesPositionIncrement() {
    if (getListViewOption() == LIST_VIEW_LARGE_ICONS) {
        return NUM_COLUMNS_IN_LARGE_ICONS_VIEW;
    }

    if (getListViewOption() == LIST_VIEW_SCRIPTS) {
        if (getListViewLayout() == PAGE_ID_FILE_MANAGER_SCRIPTS_ALTER_VIEW) {
            return NUM_COLUMNS_IN_SCRIPTS_ALTER_VIEW;
        } else {
            return 1;
        }
    }

    return 1;
}

uint32_t getFilesPageSize() {
    static const uint32_t FILE_BROWSER_FILES_PAGE_SIZE = 5;
    static const uint32_t FILE_MANAGER_FILES_PAGE_SIZE_IN_DETAILS_VIEW = 6;
    static const uint32_t FILE_MANAGER_FILES_PAGE_SIZE_IN_LARGE_ICONS_VIEW = NUM_COLUMNS_IN_LARGE_ICONS_VIEW * NUM_ROWS_IN_LARGE_ICONS_VIEW;
    static const uint32_t FILE_MANAGER_FILES_PAGE_SIZE_IN_SCRIPTS_VIEW = 3;
    static const uint32_t FILE_MANAGER_FILES_PAGE_SIZE_IN_SCRIPTS_ALTER_VIEW = NUM_COLUMNS_IN_SCRIPTS_ALTER_VIEW * NUM_ROWS_IN_SCRIPTS_ALTER_VIEW;

    if (g_fileBrowserMode) {
        return FILE_BROWSER_FILES_PAGE_SIZE;
    }

    if (getListViewOption() == LIST_VIEW_LARGE_ICONS) {
        return FILE_MANAGER_FILES_PAGE_SIZE_IN_LARGE_ICONS_VIEW;
    }
    
    if (getListViewOption() == LIST_VIEW_SCRIPTS) {
        if (getListViewLayout() == PAGE_ID_FILE_MANAGER_SCRIPTS_ALTER_VIEW) {
            return FILE_MANAGER_FILES_PAGE_SIZE_IN_SCRIPTS_ALTER_VIEW;
        } else {
            return FILE_MANAGER_FILES_PAGE_SIZE_IN_SCRIPTS_VIEW;
        }
    }

    return FILE_MANAGER_FILES_PAGE_SIZE_IN_DETAILS_VIEW;
}

FileType getFileType(uint32_t fileIndex) {
    auto fileItem = getFileItem(fileIndex);
    return fileItem ? fileItem->type : FILE_TYPE_NONE;
}

RootDirectoryType getRootDirectoryType(uint32_t fileIndex) {
    auto fileItem = getFileItem(fileIndex);
    return fileItem ? getRootDirectoryType(fileItem) : ROOT_DIRECTORY_TYPE_NONE;
}

const char *getFileIcon(uint32_t fileIndex) {
    auto fileType = getFileType(fileIndex);
    if (fileType == FILE_TYPE_NONE) {
        return nullptr;
    }

    if (getListViewOption() == LIST_VIEW_DETAILS) {
        return getFileTypeSmallIcon(fileType);
    }

    if (getListViewOption() == LIST_VIEW_SCRIPTS) {
        // the icon widget of file_manager_scripts_alter_view has the font Icons_MiscLarge
        return fileType == FILE_TYPE_APP ? "\u0095" : "\u0094";
    }

    if (fileType == FILE_TYPE_DIRECTORY) {
        return getRootDirectoryIcon(getRootDirectoryType(fileIndex));
    }

    return getFileTypeLargeIcon(fileType);
}

const char *getFileName(uint32_t fileIndex) {
    auto fileItem = getFileItem(fileIndex);
    return fileItem ? fileItem->name : "";
}

uint32_t getFileSize(uint32_t fileIndex) {
    auto fileItem = getFileItem(fileIndex);
    return fileItem ? fileItem->size : 0;
}

uint32_t getFileDateTime(uint32_t fileIndex) {
    auto fileItem = getFileItem(fileIndex);
    return fileItem ? fileItem->dateTime : 0;
}

const char *getFileDescription(uint32_t fileIndex) {
    auto fileItem = getFileItem(fileIndex);
    return fileItem && fileItem->description ? fileItem->description : "";
}

bool isFileSelected(uint32_t fileIndex) {
    return (isPageOnStack(PAGE_ID_FILE_BROWSER) || isPageOnStack(PAGE_ID_FILE_MENU)) && g_selectedFileIndex == (int32_t)fileIndex;
}

bool isSelectFileActionEnabled(uint32_t fileIndex) {
    return fileIndex < g_filesCount;
}

void selectFile(uint32_t fileIndex) {
    if (g_state != STATE_READY) {
        return;
    }

    if (fileIndex < g_filesCount) {
        auto fileItem = getFileItem(fileIndex);
        if (fileItem && fileItem->type == FILE_TYPE_DIRECTORY) {
            if (2 + strlen(g_currentDirectory) + 1 + strlen(fileItem->name) <= MAX_PATH_LENGTH) {
                stringAppendString(g_currentDirectory, MAX_PATH_LENGTH, "/");
                stringAppendString(g_currentDirectory, MAX_PATH_LENGTH, fileItem->name);
                g_filesStartPosition = 0;
                loadDirectory();
                animateLoadDirectory();
            }
        } else {
            g_selectedFileIndex = fileIndex;
            if (!g_fileBrowserMode) {
                if (isScriptsDirectory() && (getListViewOption() == LIST_VIEW_SCRIPTS || getListViewOption() == LIST_VIEW_LARGE_ICONS)) {
                    // the script of the file is started, or the page of the
                    // running app is shown again
                    const char *extension = fileItem->extension ? fileItem->extension : "";
                    char fileName[MAX_PATH_LENGTH + 1];
                    char filePath[MAX_PATH_LENGTH + 1];
                    if (strlen(fileItem->name) + strlen(extension) > MAX_PATH_LENGTH) {
                        scpiErrorMessage(SCPI_ERROR_FILE_NAME_ERROR);
                    } else {
                        stringCopy(fileName, sizeof(fileName), fileItem->name);
                        stringAppendString(fileName, sizeof(fileName), extension);
                        if (!makeAbsolutePath(fileName, filePath)) {
                            scpiErrorMessage(SCPI_ERROR_FILE_NAME_ERROR);
                        } else if (scripting::isIdle()) {
                            scripting::startScript(filePath);
                        } else if (scripting::g_state == scripting::STATE_EXECUTING && scripting::g_scriptPath && strcmp(scripting::g_scriptPath, filePath) == 0) {
                            if (fileItem->type == FILE_TYPE_APP) {
                                g_deviceAppContext.dialogOpen(nullptr);
                            } else {
                                g_deviceAppContext.infoMessage("The script is running!");
                            }
                        } else {
                            g_deviceAppContext.infoMessage("Another script is running!");
                        }
                    }
                } else {
                    pushPage(PAGE_ID_FILE_MENU);
                }
            }
        }
    }
}

bool isOpenFileEnabled() {
    auto fileItem = getFileItem(g_selectedFileIndex);
    if (!fileItem) {
        return false;
    }

    if (fileItem->type == FILE_TYPE_DLOG) {
        return true;
    }

    if (fileItem->type == FILE_TYPE_IMAGE) {
        return true;
    }

    return false;
}

void openFile() {
    popPage();

    auto fileItem = getFileItem(g_selectedFileIndex);
    if (!fileItem) {
        return;
    }

    char filePath[MAX_PATH_LENGTH + 1];
    if (!makeAbsolutePath(fileItem->name, filePath)) {
		scpiErrorMessage(SCPI_ERROR_FILE_NAME_ERROR);
        return;
    }

    if (fileItem->type == FILE_TYPE_DLOG) {
        dlog_view::g_showLatest = false;
        dlog_view::openFile(filePath);
        pushPage(gui::PAGE_ID_DLOG_VIEW);
    } else if (fileItem->type == FILE_TYPE_IMAGE) {
        openImageFile(filePath, gui::PAGE_ID_IMAGE_VIEW);
    }
}

static char g_imageFilePath[MAX_PATH_LENGTH + 1];

void openImageFile(const char *filePath, int pageId) {
    stringCopy(g_imageFilePath, MAX_PATH_LENGTH + 1, filePath);
    g_imageLoadStartTime = millis();
    g_imageLoadResult = IMAGE_DECODE_OK;
    g_openedImage.pixels = nullptr;
    pushPage(pageId);
    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_FILE_MANAGER_OPEN_IMAGE_FILE);
}

void openImageFile() {
    g_imageLoadResult = imageDecode(g_imageFilePath, &g_openedImage);
}

// The SCPI connection a file is uploaded to (MMEMory:UPLoad? to the client that
// connected last), nullptr if there is none. Only Ethernet: the serial SCPI interface
// of BB3+ is the console (stdin/stdout), not a client that takes a file.
static scpi_t *getUploadContext() {
    return ethernet::getUploadContext();
}

bool isUploadFileEnabled() {
    return getUploadContext() != nullptr;
}

void uploadFile() {
    if (!isBackgroundThread()) {
        popPage();
        using namespace scpi;
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_FILE_MANAGER_UPLOAD_FILE);
        return;
    }

    auto fileItem = getFileItem(g_selectedFileIndex);
    if (!fileItem) {
        return;
    }

    scpi_t *context = getUploadContext();
    if (!context) {
        return;
    }

    char filePath[MAX_PATH_LENGTH + 1];
    if (!makeAbsolutePath(fileItem->name, filePath)) {
		scpiErrorMessage(SCPI_ERROR_FILE_NAME_ERROR);
        return;
    }

    int err;
    if (!file_transfer::upload(filePath, context, &err)) {
		scpiErrorMessage(err);
    }
}

static char g_fileNameWithoutExtension[MAX_PATH_LENGTH + 1];

void onRenameFileOk(char *fileNameWithoutExtension) {
    stringCopy(g_fileNameWithoutExtension, sizeof(g_fileNameWithoutExtension), fileNameWithoutExtension);

    if (!isBackgroundThread()) {
        popPage();
        using namespace scpi;
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_FILE_MANAGER_RENAME_FILE);
    } else {
        doRenameFile();
    }
}

void doRenameFile() {
    auto fileItem = getFileItem(g_selectedFileIndex);
    if (!fileItem) {
        return;
    }

    // source file path
    char srcFilePath[MAX_PATH_LENGTH + 1];
    if (!makeAbsolutePath(fileItem->name, srcFilePath)) {
		scpiErrorMessage(SCPI_ERROR_FILE_NAME_ERROR);
        return;
    }

    // destination file path
    const char *extension = strrchr(fileItem->name, '.');
    
    char dstFileName[MAX_PATH_LENGTH + 1];
    
    if (strlen(g_fileNameWithoutExtension) + (extension ? strlen(extension) : 0) > MAX_PATH_LENGTH) {
		scpiErrorMessage(SCPI_ERROR_FILE_NAME_ERROR);
        return;
    }
    
    stringCopy(dstFileName, sizeof(dstFileName), g_fileNameWithoutExtension);
    if (extension) {
        stringAppendString(dstFileName, MAX_PATH_LENGTH, extension);
    }
    
    char dstFilePath[MAX_PATH_LENGTH + 1];
    if (!makeAbsolutePath(dstFileName, dstFilePath)) {
		scpiErrorMessage(SCPI_ERROR_FILE_NAME_ERROR);
        return;
    }

    int err;
    if (!storage::moveFile(srcFilePath, dstFilePath, &err)) {
		scpiErrorMessage(err);
    }
}

void renameFile() {
    popPage();

    auto fileItem = getFileItem(g_selectedFileIndex);
    if (!fileItem) {
        return;
    }

    char fileNameWithoutExtension[MAX_PATH_LENGTH + 1];
    
    const char *str = strrchr(fileItem->name, '.');
    if (str) {
        auto n = str - fileItem->name;
        memcpy(fileNameWithoutExtension, fileItem->name, n);
        fileNameWithoutExtension[n] = 0;
    } else {
        stringCopy(fileNameWithoutExtension, MAX_PATH_LENGTH, fileItem->name);
    }

    startTextKeypad(0, fileNameWithoutExtension, 1, MAX_PATH_LENGTH, false, onRenameFileOk, popPage);
}

void deleteFile() {
    if (!isBackgroundThread()) {
        popPage();
        using namespace scpi;
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_FILE_MANAGER_DELETE_FILE);
        return;
    }

    auto fileItem = getFileItem(g_selectedFileIndex);
    if (!fileItem) {
        return;
    }

    char filePath[MAX_PATH_LENGTH + 1];
    if (!makeAbsolutePath(fileItem->name, filePath)) {
		scpiErrorMessage(SCPI_ERROR_FILE_NAME_ERROR);
        return;
    }

    int err;
    if (!storage::deleteFile(filePath, &err)) {
		scpiErrorMessage(err);
    }
}

void onEncoder(int counter) {
#if defined(EEZ_PLATFORM_SIMULATOR)
    counter = -counter;
#endif
    counter *= getFilesPositionIncrement();
    int32_t newPosition = getFilesStartPosition() + counter;
    if (newPosition < 0) {
        newPosition = 0;
    }
    setFilesStartPosition(newPosition);
}

void openFileManager() {
    g_fileBrowserMode = false;
    loadDirectory();
    showPage(PAGE_ID_FILE_MANAGER);
}

int FileBrowserPage::getDirty() {
    return g_selectedFileIndex != -1;
}

bool FileBrowserPage::showAreYouSureOnDiscard() {
    return false;
}

void FileBrowserPage::set() {
    popPage();

    auto fileItem = getFileItem(g_selectedFileIndex);
    if (!fileItem) {
        return;
    }

    char filePath[MAX_PATH_LENGTH + 1];
    if (!makeAbsolutePath(fileItem->name, filePath)) {
		scpiErrorMessage(SCPI_ERROR_FILE_NAME_ERROR);
        return;
    }

    g_fileBrowserOnFileSelected(filePath);
}

void browseForFile(const char *title, const char *directory, FileType fileType, DialogType dialogType, void(*onFileSelected)(const char *filePath), bool (*nameFilter)(const char *), bool (*fileTypeFilter)(FileType)) {
    g_fileBrowserMode = true;
    g_dialogType = dialogType;
    g_fileBrowserTitle = title;
    g_fileBrowserFileType = fileType;
    g_fileBrowserFileTypeFilter = fileTypeFilter;
    g_fileBrowserNameFilter = nameFilter;
    g_fileBrowserOnFileSelected = onFileSelected;

    stringCopy(g_currentDirectory, sizeof(g_currentDirectory), directory);
    loadDirectory();

    pushPage(PAGE_ID_FILE_BROWSER);
}

bool isSaveDialog() {
    return g_fileBrowserMode && g_dialogType == DIALOG_TYPE_SAVE;
}

void onNewFileOk(char *fileNameWithoutExtension) {
    popPage();

    const char *extension = getExtensionFromFileType(g_fileBrowserFileType);
    if (endsWithNoCase(fileNameWithoutExtension, extension)) {
        extension = "";
    }

    char fileName[MAX_PATH_LENGTH + 1];
    if (strlen(fileNameWithoutExtension) + strlen(extension) > MAX_PATH_LENGTH) {
		scpiErrorMessage(SCPI_ERROR_FILE_NAME_ERROR);
        return;
    }

    stringCopy(fileName, sizeof(fileName), fileNameWithoutExtension);
    stringAppendString(fileName, MAX_PATH_LENGTH, extension);

    char filePath[MAX_PATH_LENGTH + 1];
    if (!makeAbsolutePath(fileName, filePath)) {
		scpiErrorMessage(SCPI_ERROR_FILE_NAME_ERROR);
        return;
    }

    g_fileBrowserOnFileSelected(filePath);
}

void newFile() {
    if (isSaveDialog()) {
        popPage();
        startTextKeypad(0, 0, 1, MAX_PATH_LENGTH, false, onNewFileOk, popPage);
    }
}

bool isStorageAlarm() {
    uint64_t usedSpace;
    uint64_t freeSpace;
    if (storage::getInfo(usedSpace, freeSpace, true)) { // "true" means get storage info from cache
        auto totalSpace = usedSpace + freeSpace;
        auto percent = (int)floor(100.0 * freeSpace / totalSpace);
        if (percent >= 10) {
            return false;
        }
    }
    return true;
}

// "<free> (<percent>%) free of <total>", from the cached storage info
static void getStorageInfoText(char *text, int count) {
    uint64_t usedSpace;
    uint64_t freeSpace;
    if (!storage::getInfo(usedSpace, freeSpace, true)) {
        stringCopy(text, count, "Calculating storage info...");
        return;
    }

    auto totalSpace = usedSpace + freeSpace;

    char freeText[32];
    formatBytes(freeSpace, freeText, sizeof(freeText));
    char totalText[32];
    formatBytes(totalSpace, totalText, sizeof(totalText));
    int percent = totalSpace > 0 ? (int)floor(100.0 * freeSpace / totalSpace) : 0;

    snprintf(text, count, "%s (%d%%) free of %s", freeText, percent, totalText);
}

// the storage info in the root directory (or when the storage is almost full),
// otherwise the number of items in the directory
void getStorageInfo(Value& value) {
    if (!g_fileBrowserMode && g_state == STATE_READY) {
        static char text[96];
        if (isStorageAlarm() || isRootDirectory()) {
            getStorageInfoText(text, sizeof(text));
        } else if (g_filesCount == 1) {
            stringCopy(text, sizeof(text), "1 item");
        } else {
            snprintf(text, sizeof(text), "%u items ", (unsigned int)g_filesCount);
        }
        value = text;
    }
}

} // namespace file_manager

using namespace file_manager;

void data_file_manager_current_directory(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[MAX_PATH_LENGTH + 1];
        getCurrentDirectoryTitle(text, sizeof(text));
        value = text;
    }
}

void data_file_manager_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getState();
    }
}

void data_file_manager_has_parent(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = hasParent() ? 1 : 0;
    }
}

void data_file_manager_layout(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getListViewLayout();
    }
}

void data_file_manager_files(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = (int)MAX(getFilesCount(), getFilesPageSize());
    } else if (operation == DATA_OPERATION_YT_DATA_GET_SIZE) {
        value = Value(getFilesCount(), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION) {
        value = Value(getFilesStartPosition(), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_SET_POSITION) {
        setFilesStartPosition(value.getUInt32());
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION_INCREMENT) {
        value = Value(getFilesPositionIncrement(), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_PAGE_SIZE) {
        value = Value(getFilesPageSize(), VALUE_TYPE_UINT32);
    }
}

void data_file_manager_file_icon(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = getFileIcon(cursor);
    }
}

void data_file_manager_file_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto fileType = getFileType(cursor);
        if (fileType != FILE_TYPE_NONE) {
            value = Value(getFileName(cursor), VALUE_TYPE_STRING, STRING_OPTIONS_FILE_ELLIPSIS);
        }
    }
}

void data_file_manager_file_has_description(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto fileType = getFileType(cursor);
        if (fileType != FILE_TYPE_NONE) {
            value = strlen(getFileDescription(cursor)) > 0;
        }
    }
}

void data_file_manager_file_description(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto fileType = getFileType(cursor);
        if (fileType != FILE_TYPE_NONE) {
            value = getFileDescription(cursor);
        }
    }
}

void data_file_manager_file_size(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto fileType = getFileType(cursor);
        if (fileType == FILE_TYPE_DIRECTORY) {
            value = "<dir>";
        } else if (fileType != FILE_TYPE_NONE) {
            static char text[32];
            formatBytes(getFileSize(cursor), text, sizeof(text));
            value = text;
        }
    }
}

// the time of a file changed today ("hh:mm:ss", with AM or PM in a 12 hour
// format), otherwise its date ("dd-mm-yy" or "mm-dd-yy")
static void getFileDateTimeText(uint32_t dateTime, char *text, int count) {
    int year, month, day, hour, minute, second;
    datetime::breakTime(dateTime, year, month, day, hour, minute, second);

    int yearNow, monthNow, dayNow, hourNow, minuteNow, secondNow;
    datetime::breakTime(datetime::now(), yearNow, monthNow, dayNow, hourNow, minuteNow, secondNow);

    auto format = persist_conf::devConf.dateTimeFormat;
    if (yearNow == year && monthNow == month && dayNow == day) {
        if (format == datetime::FORMAT_DMY_24 || format == datetime::FORMAT_MDY_24) {
            snprintf(text, count, "%02d:%02d:%02d", hour, minute, second);
        } else {
            bool am;
            datetime::convertTime24to12(hour, am);
            snprintf(text, count, "%02d:%02d:%02d %s", hour, minute, second, am ? "AM" : "PM");
        }
    } else {
        if (format == datetime::FORMAT_DMY_24 || format == datetime::FORMAT_DMY_12) {
            snprintf(text, count, "%02d-%02d-%02d", day, month, year % 100);
        } else {
            snprintf(text, count, "%02d-%02d-%02d", month, day, year % 100);
        }
    }
}

void data_file_manager_file_date_time(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto fileType = getFileType(cursor);
        if (fileType != FILE_TYPE_NONE) {
            static char text[32];
            getFileDateTimeText(getFileDateTime(cursor), text, sizeof(text));
            value = text;
        }
    }
}

void data_file_manager_file_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = isFileSelected(cursor);
    }
}

void data_file_manager_open_file_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isOpenFileEnabled();
    }
}

void data_file_manager_upload_file_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isUploadFileEnabled();
    }
}

void data_file_manager_opened_image(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET_BITMAP_IMAGE) {
        if (g_openedImage.pixels) {
            value = Value(&g_openedImage, VALUE_TYPE_POINTER);
        }
    }
}

// the file name of the opened image, shown over the image (a screenshot looks
// like the live page otherwise)
void data_file_manager_opened_image_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const char *name = strrchr(g_imageFilePath, '/');
        value = name ? name + 1 : g_imageFilePath;
    }
}

void data_file_manager_browser_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_fileBrowserTitle;
    }
}

void data_file_manager_browser_is_save_dialog(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isSaveDialog();
    }
}

void data_file_manager_storage_alarm(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isStorageAlarm();
    }
}

void data_file_manager_storage_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        getStorageInfo(value);
    }
}

void data_file_manager_is_list_view_option_available(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isRootDirectory() || isScriptsDirectory();
    }
}

void data_file_manager_list_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getListViewOption();
    }
}

void data_file_manager_sort_files_option(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getSortFilesOption();
    }
}

void data_file_manager_image_open_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        if (g_openedImage.pixels) {
            value = 1;
        } else if (g_imageLoadResult != IMAGE_DECODE_OK) {
            value = 1 + g_imageLoadResult;
        } else {
            value = 0;
        }
    }
}

// The image decoder doesn't report its progress, the progress bar shows an
// estimate: 1 % every 5 ms up to 90 % (450 ms), then 1 % every 50 ms up to 95 %
// (700 ms), then 1 % every 500 ms. It moves in steps of 40 ms.
void data_file_manager_image_open_progress(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    static const uint32_t STEP_MS = 40;
    // the time is counted in units of 5 ms: 1 % per unit up to 90 %, then 1 %
    // per 10 units up to 95 % (at the unit 140), then 1 % per 100 units
    static const uint32_t MS_PER_UNIT = 5;
    static const int FAST_END_PERCENT = 90;
    static const int SLOW_END_PERCENT = 95;
    static const int SLOW_END_UNIT = FAST_END_PERCENT + (SLOW_END_PERCENT - FAST_END_PERCENT) * 10;

    if (operation == DATA_OPERATION_GET) {
        int progress = ((millis() / STEP_MS) * STEP_MS - g_imageLoadStartTime) / MS_PER_UNIT;
        if (progress > SLOW_END_UNIT) {
            progress = SLOW_END_PERCENT + (progress - SLOW_END_UNIT) / 100;
        } else if (progress > FAST_END_PERCENT) {
            progress = FAST_END_PERCENT + (progress - FAST_END_PERCENT) / 10;
        }
        
        if (progress > 100) {
            progress = 100;
        } else if (progress < 0) {
            progress = 0;
        }

        value = progress;
    }
}

void action_show_file_manager() {
    file_manager::openFileManager();
}

void action_file_manager_go_to_parent() {
    goToParent();
}

void action_file_manager_select_file() {
    selectFile(getFoundWidgetAtDown().cursor);
}

void action_file_manager_open_file() {
    openFile();
}

void action_file_manager_upload_file() {
    uploadFile();
}

void action_file_manager_rename_file() {
    renameFile();
}

void action_file_manager_delete_file() {
    deleteFile();
}

void action_file_manager_select_list_view() {
    toggleListViewOption();
}

// the icons are from Icons_MiscSmall (the icons for the Oswald14 texts,
// Oswald14 is the font of the small select page select_enum_item_popup_item_S)
EnumItem g_enumDefinition_FILE_MANAGER_SORT_BY[] = {
    { SORT_FILES_BY_NAME_ASC,  FONT_TAG_ICONS_MISC_SMALL "\u00AA" FONT_TAG_END " Name" },
    { SORT_FILES_BY_NAME_DESC, FONT_TAG_ICONS_MISC_SMALL "\u00AB" FONT_TAG_END " Name" },
    { SORT_FILES_BY_SIZE_ASC,  FONT_TAG_ICONS_MISC_SMALL "\u00AC" FONT_TAG_END " Size" },
    { SORT_FILES_BY_SIZE_DESC, FONT_TAG_ICONS_MISC_SMALL "\u00AD" FONT_TAG_END " Size" },
    { SORT_FILES_BY_TIME_ASC,  FONT_TAG_ICONS_MISC_SMALL "\u00AE" FONT_TAG_END " Time" },
    { SORT_FILES_BY_TIME_DESC, FONT_TAG_ICONS_MISC_SMALL "\u00AF" FONT_TAG_END " Time" },
    { 0, 0 }
};

static void onSetFileManagerSortBy(uint16_t value) {
    popPage();
    setSortFilesOption((SortFilesOption)value);
}

void action_file_manager_sort_by() {
	pushSelectFromEnumPage(ENUM_DEFINITION_FILE_MANAGER_SORT_BY, getSortFilesOption(), NULL, onSetFileManagerSortBy, true);
}

void action_file_manager_new_file() {
    newFile();
}

} // namespace gui

using namespace gui::file_manager;

void onStorageFileChangeHook(const char *filePath1, const char *filePath2) {
    if (!isPageOnStack(PAGE_ID_FILE_MANAGER) && !isPageOnStack(PAGE_ID_FILE_BROWSER)) {
        return;
    }

    char dirPath[MAX_PATH_LENGTH + 1];
    getParentDir(filePath1, dirPath);

    if (strcmp(dirPath, g_currentDirectory) == 0) {
        loadDirectory();
        return;
    }

    if (filePath2) {
        onStorageFileChangeHook(filePath2);
    }
}

} // namespace eez
