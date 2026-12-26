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

// The recording the history page shows: one of the field history (history.h), also while it is
// in progress, or a DLOG file. It is read in its own thread, a long file takes some time.
// Everything here is for the GUI thread if it doesn't say otherwise.

#include <stdint.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <bb3/dlog/dlog_edits.h>
#include <bb3/dlog/dlog_file.h>
#include <bb3/dlog/dlog_rows.h>
#include <bb3/history/data_source.h>

namespace eez {
namespace history_view {

enum RecordingState {
    RECORDING_NONE,
    // also a recording of the history that has not started, or is being saved
    RECORDING_OPENING,
    RECORDING_READY,
    RECORDING_ERROR
};

struct RecordingInfo {
    RecordingState state = RECORDING_NONE;
    // another one each time a recording is opened
    uint32_t id = 0;
    // Of a recording of the history, its id is 0 if it is only a DLOG file. Its samples are deleted some
    // days after a recording with a file: then the file is read (isFile).
    history::Recording stored;
    bool isFile = false;
    // the DLOG file, empty: a recording of the history that has none
    std::string filePath;
    // the recording is in progress
    bool isLive = false;
    // it is not in the history any more
    bool isDeleted = false;
    // how a recording of the history was shown the last time (saved_view.h), as it was saved when it was opened
    std::string savedView;
    // What the user changed in the DLOG file: how it is shown (dlog_view.h), it counts and not the savedView,
    // the comment and the bookmarks. nullptr: there is no finished file.
    std::shared_ptr<const dlog_file::Edits> edits;
    uint32_t fileCrc = 0; // dlog_file::getFileCrc
    // The rest only when it is ready. The parameters are the ones of the header of the file,
    // of a live recording the ones at its start. Of the samples of the history: a Y axis for each
    // column of the recording.
    std::shared_ptr<const dlog_file::Parameters> parameters;
    // of the file, or of the samples in the history
    uint64_t size = 0;
    // where the rows are
    dlog_file::RowAxis rowAxis;
    uint64_t numRows = 0;
    // the points can be made of the rows before this one
    uint64_t numReadyRows = 0;
    // for getPointPeriod
    uint32_t blockRows = 1;
};

// Closes the one that is open. The state is RECORDING_OPENING until it is read.
void openRecording(const std::string &filePath);
// a recording of the history
void openStoredRecording(int64_t id);
// Asks for new rows and for the parts of the file not read yet, and takes what has changed.
// In every frame while the recording is shown.
void updateRecording();
const RecordingInfo &getRecordingInfo();
// The recording of the history was changed, e.g. its name.
void reloadRecording();
// The period of the points that are made fast, not shorter than the asked one.
double getPointPeriod(const RecordingInfo &info, double period);

// The names of its fields are the numbers of the columns, from 0. The events are the bookmarks, of a
// recording of the history all the ones of its modules.
DataSource &getRecordingSource();

// The DLOG file of the recording is finished, so it can be changed.
bool canEditRecording();
// Changes the file, in the thread. One with the same key that has not started yet is replaced, if the key
// is not empty. A message tells if the file can't be written, with a key only once.
void editRecording(const std::string &key, std::function<void(dlog_file::Edits &edits)> change);
// all the ones of the file, in the order of the rows
void editBookmarks(std::function<void(std::vector<dlog_bookmarks::Bookmark> &bookmarks)> change);

// The header of a DLOG file, any thread. False if there is no such file or it can't be read:
// err is then an SCPI error.
struct RecordingHeader {
    std::shared_ptr<const dlog_file::Parameters> parameters;
    uint64_t fileSize;
    uint32_t dataOffset;
    uint32_t numRows;
    uint32_t rowSize;
};
bool readRecordingHeader(const std::string &filePath, RecordingHeader &header, int &err);
// DataSource::getSamples and openSamples of a column (from 0) of the file, any thread.
history::Result readFileSamples(const std::string &filePath, const RecordingHeader &header, int column, double from, double to,
                                uint32_t maxCount, history::Samples &samples);
history::Result openFileSamples(const std::string &filePath, const RecordingHeader &header, int column, double from, double to,
                                std::shared_ptr<analysis::SampleReader> &reader);

// Sends the open file to the computer connected over Ethernet (MMEMory:UPLoad).
bool canUploadRecording();
void uploadRecording();
// the background thread, BACKGROUND_MESSAGE_DLOG_UPLOAD_FILE
void onUploadRecordingMessage();

} // namespace history_view
} // namespace eez
