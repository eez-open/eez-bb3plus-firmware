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

#pragma once

#include <bb3/storage/file_type.h>

namespace eez {
namespace gui {
namespace file_manager {

enum State {
    STATE_STARTING,
    STATE_LOADING,
    STATE_READY,
    STATE_NOT_PRESENT
};

enum ListViewOption {
    LIST_VIEW_DETAILS,
    LIST_VIEW_LARGE_ICONS
};

ListViewOption getListViewOption();
int getListViewLayout();
void toggleListViewOption();
SortFilesOption getSortFilesOption();
void setSortFilesOption(SortFilesOption sortFilesOption);
void getCurrentDirectoryTitle(char *text, int count);
State getState();
bool isRootDirectory();
uint32_t getFilesCount();
uint32_t getFilesStartPosition();
void setFilesStartPosition(uint32_t position);
uint32_t getFilesPositionIncrement();
uint32_t getFilesPageSize();
FileType getFileType(uint32_t fileIndex);
RootDirectoryType getRootDirectoryType(uint32_t fileIndex);
const char *getFileIcon(uint32_t fileIndex);
const char *getFileName(uint32_t fileIndex);
uint32_t getFileSize(uint32_t fileIndex);
uint32_t getFileDateTime(uint32_t fileIndex);
bool isFileSelected(uint32_t fileIndex);
bool isSelectFileActionEnabled(uint32_t fileIndex);
void selectFile(uint32_t fileIndex);
bool isOpenFileEnabled();
void openFile();
bool isUploadFileEnabled();
void uploadFile();
void renameFile();
void deleteFile();

void openImageFile(const char *filePath, int pageId);
void openImageFile();

// PAGE_ID_FILE_MANAGER
class FileManagerPage : public Page {
public:
    void pageAlloc() override;
    void pageWillAppear() override;
};

// PAGE_ID_FILE_BROWSER, opened with browseForFile. It lists its folder with the
// same data as the file manager page, which can be hidden on another page stack
// then.
class FileBrowserPage : public SetPage {
public:
    int getDirty() override;
    bool showAreYouSureOnDiscard() override;
    void set() override;
};

enum DialogType {
    DIALOG_TYPE_OPEN,
    DIALOG_TYPE_SAVE
};

void browseForFile(const char *title, const char *directory, FileType fileType, DialogType dialogType, void (*onFileSelected)(const char *filePath), bool (*nameFilter)(const char *) = nullptr, bool (*fileTypeFilter)(FileType) = nullptr);

bool isSaveDialog();
void newFile();

void doLoadDirectory();
void doRenameFile();

bool isStorageAlarm();
void getStorageInfo(Value &value);

} // namespace file_manager
} // namespace gui
} // namespace eez
