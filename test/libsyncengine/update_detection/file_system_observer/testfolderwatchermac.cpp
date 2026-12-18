
/*
 * Infomaniak kDrive - Desktop
 * Copyright (C) 2023-2026 Infomaniak Network SA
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

#include "testfolderwatchermac.h"

#include "version.h"
#include "requests/parameterscache.h"
#include "test_classes/syncpaltest.h"
#include "test_utility/localtemporarydirectory.h"
#include "update_detection/file_system_observer/folderwatcher_mac.h"
#include "update_detection/file_system_observer/localfilesystemobserverworker.h"

#include <CoreServices/CoreServices.h>

namespace KDC {

void TestFolderWatcher_mac::setUp() {
    TestBase::start();
    (void) ParametersCache::instance(true);
}

void TestFolderWatcher_mac::tearDown() {
    ParametersCache::reset();
    TestBase::stop();
}

void TestFolderWatcher_mac::testGetOpType() {
    CPPUNIT_ASSERT_EQUAL(OperationType::Create, FolderWatcher_mac::getOpType(kFSEventStreamEventFlagItemCreated));
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, FolderWatcher_mac::getOpType(kFSEventStreamEventFlagItemRemoved));
    CPPUNIT_ASSERT_EQUAL(OperationType::Edit, FolderWatcher_mac::getOpType(kFSEventStreamEventFlagItemModified));
    CPPUNIT_ASSERT_EQUAL(OperationType::Edit, FolderWatcher_mac::getOpType(kFSEventStreamEventFlagItemInodeMetaMod));
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, FolderWatcher_mac::getOpType(kFSEventStreamEventFlagItemRenamed));
    CPPUNIT_ASSERT_EQUAL(OperationType::Rights, FolderWatcher_mac::getOpType(kFSEventStreamEventFlagItemChangeOwner));
    CPPUNIT_ASSERT_EQUAL(OperationType::None, FolderWatcher_mac::getOpType(kFSEventStreamEventFlagNone));
    CPPUNIT_ASSERT_EQUAL(OperationType::None, FolderWatcher_mac::getOpType(kFSEventStreamEventFlagItemXattrMod));
}

void TestFolderWatcher_mac::testLostChangesInvalidateSnapshot() {
    class LocalFileSystemObserverWorkerMock : public LocalFileSystemObserverWorker {
        public:
            using LocalFileSystemObserverWorker::LocalFileSystemObserverWorker;

            void setSnapshotValid() { _liveSnapshot.setValid(true); }
            const auto &pendingFileEvents() const { return _pendingFileEvents; }
    };

    const LocalTemporaryDirectory tempDir;
    const auto syncPal = std::make_shared<SyncPalTest>(tempDir.path() / "sync.db", KDRIVE_VERSION_STRING, true);
    LocalFileSystemObserverWorkerMock parent(syncPal, "Local File System Observer", "LFSO");
    FolderWatcher_mac testObj(&parent, tempDir.path());

    const SyncPath filePath = tempDir.path() / "file.txt";
    const CFStringRef cfPaths[] = {
            CFStringCreateWithCString(nullptr, tempDir.path().c_str(), kCFStringEncodingUTF8),
            CFStringCreateWithCString(nullptr, filePath.c_str(), kCFStringEncodingUTF8),
    };
    const CFArrayRef eventPaths = CFArrayCreate(nullptr, (const void **) cfPaths, 2, &kCFTypeArrayCallBacks);
    const FSEventStreamEventId eventIds[] = {1, 2};

    // The loss must be handled wherever it occurred, and each time it occurs.
    for (const FSEventStreamEventFlags origin:
         {kFSEventStreamEventFlagNone, kFSEventStreamEventFlagUserDropped, kFSEventStreamEventFlagKernelDropped}) {
        parent.setSnapshotValid();
        syncPal->setRestart(false);

        const FSEventStreamEventFlags eventFlags[] = {kFSEventStreamEventFlagMustScanSubDirs | origin,
                                                      kFSEventStreamEventFlagItemCreated};
        FolderWatcher_mac::callback(nullptr, &testObj, 2, const_cast<__CFArray *>(eventPaths), eventFlags, eventIds);
        CPPUNIT_ASSERT(!parent.liveSnapshot().isValid());
        CPPUNIT_ASSERT(syncPal->restart());
    }

    // The regular events received along with the loss are queued until the snapshot has been rebuilt.
    CPPUNIT_ASSERT_EQUAL(size_t{3}, parent.pendingFileEvents().size());
    for (const auto &[path, opType]: parent.pendingFileEvents()) {
        CPPUNIT_ASSERT(path == filePath);
        CPPUNIT_ASSERT_EQUAL(OperationType::Create, opType);
    }

    CFRelease(eventPaths);
    for (const auto &cfPath: cfPaths) CFRelease(cfPath);
}

} // namespace KDC
