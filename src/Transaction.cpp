// Copyright 2011 Boris Kogan (boris@thekogans.net)
//
// This file is part of libthekogans_oodb.
//
// libthekogans_oodb is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// libthekogans_oodb is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with libthekogans_oodb. If not, see <http://www.gnu.org/licenses/>.

#include <string>
#include "thekogans/util/Path.h"
#include "thekogans/util/GUID.h"
#include "thekogans/util/File.h"
#include "thekogans/util/Exception.h"
#include "thekogans/util/Constants.h"
#include "thekogans/util/Vectorizer.h"
#include "thekogans/oodb/File.h"

namespace thekogans {
    namespace oodb {

        namespace {
            static constexpr std::size_t MIN_VECTORIZER_CHUNK_SIZE = 100;
        }

        File::Transaction::Transaction (File *file_) :
                file (file_),
                guard (file->mutex) {
            if (THEKOGANS_UTIL_LIKELY (file->phase == PHASE_NONE)) {
                file->phase = PHASE_IN_PROGRESS;
            }
            else {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Nested transactions are not supported.");
            }
        }

        File::Transaction::~Transaction () {
            if (file->phase != PHASE_NONE) {
                file->phase = PHASE_ABORT;
                file->size = file->GetSize ();
                file->Clear (true);
                std::vector<Producer<FileTransactionEvents>::SubscriberInfo> totalAbortedObjects;
                if (file->Producer<FileTransactionEvents>::GetSubscribers (totalAbortedObjects, true) != 0) {
                    for (std::size_t i = 0; i < totalAbortedObjects.size (); ++i) {
                        typename util::Subscriber<FileTransactionEvents>::SharedPtr subscriber =
                            totalAbortedObjects[i].first.GetSharedPtr ();
                        if (subscriber != nullptr) {
                            Producer<FileTransactionEvents>::SharedPtr producer = subscriber;
                            if (producer != nullptr) {
                                producer->GetSubscribers (totalAbortedObjects, true);
                            }
                        }
                    }
                    struct ReloadJob : public util::Vectorizer::Job {
                        File *file;
                        std::vector<Producer<FileTransactionEvents>::SubscriberInfo> &totalAbortedObjects;
                        ReloadJob (
                            File *file_,
                            std::vector<Producer<FileTransactionEvents>::SubscriberInfo> &totalAbortedObjects_) :
                            file (file_),
                            totalAbortedObjects (totalAbortedObjects_) {}
                        virtual void Execute (
                                std::size_t startIndex,
                                std::size_t endIndex,
                                std::size_t /*rank*/) noexcept override {
                            for (; startIndex < endIndex; ++startIndex) {
                                auto subscriber = totalAbortedObjects[startIndex].first.GetSharedPtr ();
                                if (subscriber != nullptr) {
                                    totalAbortedObjects[startIndex].second->DeliverEvent (
                                        std::bind (
                                            &FileTransactionEvents::OnFileTransactionAbort,
                                            std::placeholders::_1,
                                            file),
                                        subscriber);
                                }
                            }
                        }
                        virtual std::size_t Size () const noexcept override {
                            return totalAbortedObjects.size ();
                        }
                    } reloadJob (file, totalAbortedObjects);
                    util::GlobalVectorizer::Instance ()->Execute (
                        reloadJob,
                        MAX (
                            util::GlobalVectorizer::Instance ()->GetDefaultChunkSize (reloadJob.Size ()),
                            MIN_VECTORIZER_CHUNK_SIZE));
                }
                file->phase = PHASE_NONE;
            }
        }

        void File::Transaction::Commit (bool clearCache) {
            if (file->GetTransactionPhase () == PHASE_IN_PROGRESS) {
                // =========================================================================
                // STEP 1: DETERMINISTIC CONVERGENT SETTLEMENT LOOP (PHASE 1 ONLY)
                // =========================================================================
                file->phase = PHASE_ALLOC;
                std::vector<Producer<FileTransactionEvents>::SubscriberInfo> totalCommittedObjects;
                totalCommittedObjects.reserve (file->Producer<FileTransactionEvents>::GetSubscriberCount () * 2);
                std::vector<Producer<FileTransactionEvents>::SubscriberInfo> currentDirtyBatch;
                std::size_t iterations = 0;
                static constexpr std::size_t MAX_CONVERGENCE_WAVES = 32;
                while (file->Producer<FileTransactionEvents>::GetSubscribers (currentDirtyBatch, true) != 0) {
                    // DEFENSIVE CEILING: If we hit this, a cyclic dirty loop has been detected!
                    if (THEKOGANS_UTIL_UNLIKELY (++iterations > MAX_CONVERGENCE_WAVES)) {
                        THEKOGANS_UTIL_THROW_ERROR_CODE_EXCEPTION (
                            THEKOGANS_UTIL_OS_ERROR_CODE_ELOOP); // Crash/Abort before corrupting disk!
                    }
                    for (std::size_t i = 0; i < currentDirtyBatch.size (); ++i) {
                        typename util::Subscriber<FileTransactionEvents>::SharedPtr subscriber =
                            currentDirtyBatch[i].first.GetSharedPtr ();
                        if (subscriber != nullptr) {
                            Producer<FileTransactionEvents>::SharedPtr producer = subscriber;
                            if (producer != nullptr) {
                                producer->GetSubscribers (currentDirtyBatch, true);
                            }
                        }
                    }
                    struct AllocJob : public util::Vectorizer::Job {
                        File *file;
                        std::vector<Producer<FileTransactionEvents>::SubscriberInfo> &currentDirtyBatch;
                        AllocJob (
                            File *file_,
                            std::vector<Producer<FileTransactionEvents>::SubscriberInfo> &currentDirtyBatch_) :
                            file (file_),
                            currentDirtyBatch (currentDirtyBatch_) {}
                        virtual void Execute (
                                std::size_t startIndex,
                                std::size_t endIndex,
                                std::size_t /*rank*/) noexcept override {
                            for (; startIndex < endIndex; ++startIndex) {
                                auto subscriber = currentDirtyBatch[startIndex].first.GetSharedPtr ();
                                if (subscriber != nullptr) {
                                    currentDirtyBatch[startIndex].second->DeliverEvent (
                                        std::bind (
                                            &FileTransactionEvents::OnFileTransactionCommit,
                                            std::placeholders::_1,
                                            file,
                                            PHASE_ALLOC),
                                        subscriber);
                                }
                            }
                        }
                        virtual std::size_t Size () const noexcept override {
                            return currentDirtyBatch.size ();
                        }
                    } allocJob (file, currentDirtyBatch);
                    util::GlobalVectorizer::Instance ()->Execute (
                        allocJob,
                        MAX (
                            util::GlobalVectorizer::Instance ()->GetDefaultChunkSize (allocJob.Size ()),
                            MIN_VECTORIZER_CHUNK_SIZE));
                    if (totalCommittedObjects.empty ()) {
                        totalCommittedObjects = std::move (currentDirtyBatch);
                    }
                    else {
                        totalCommittedObjects.insert (
                            totalCommittedObjects.end (),
                            std::make_move_iterator (currentDirtyBatch.begin ()),
                            std::make_move_iterator (currentDirtyBatch.end ()));
                    }
                    currentDirtyBatch.clear ();
                }
                // =========================================================================
                // STEP 1.5: DEDUPLICATE COMMITTED OBJECTS (ZERO EXTRA ALLOCATIONS)
                // =========================================================================
                using SubscriberInfo = Producer<FileTransactionEvents>::SubscriberInfo;
                std::sort (
                    totalCommittedObjects.begin (),
                    totalCommittedObjects.end (),
                    [] (const SubscriberInfo &a, const SubscriberInfo &b) {
                        return a.first < b.first;
                    });
                totalCommittedObjects.erase (
                    std::unique (
                        totalCommittedObjects.begin (),
                        totalCommittedObjects.end (),
                        [] (const SubscriberInfo &a, const SubscriberInfo &b) {
                            return a.first == b.first;
                        }),
                    totalCommittedObjects.end ());
                // =========================================================================
                // STEP 2: UNIFIED FLUSH PASS (PHASE 2 ONLY)
                // =========================================================================
                file->phase = PHASE_FLUSH;
                struct FlushJob : public util::Vectorizer::Job {
                    File *file;
                    std::vector<Producer<FileTransactionEvents>::SubscriberInfo> &totalCommittedObjects;
                    FlushJob (
                        File *file_,
                        std::vector<Producer<FileTransactionEvents>::SubscriberInfo> &totalCommittedObjects_) :
                        file (file_),
                        totalCommittedObjects (totalCommittedObjects_) {}
                    virtual void Execute (
                            std::size_t startIndex,
                            std::size_t endIndex,
                            std::size_t /*rank*/) noexcept override {
                        for (; startIndex < endIndex; ++startIndex) {
                            auto subscriber = totalCommittedObjects[startIndex].first.GetSharedPtr ();
                            if (subscriber != nullptr) {
                                totalCommittedObjects[startIndex].second->DeliverEvent (
                                    std::bind (
                                        &FileTransactionEvents::OnFileTransactionCommit,
                                        std::placeholders::_1,
                                        file,
                                        PHASE_FLUSH),
                                    subscriber);
                            }
                        }
                    }
                    virtual std::size_t Size () const noexcept override {
                        return totalCommittedObjects.size ();
                    }
                } flushJob (file, totalCommittedObjects);
                util::GlobalVectorizer::Instance ()->Execute (
                    flushJob,
                    MAX (
                        util::GlobalVectorizer::Instance ()->GetDefaultChunkSize (flushJob.Size ()),
                        MIN_VECTORIZER_CHUNK_SIZE));
                // =========================================================================
                // STEP 3: WRITE AHEAD LOG (WAL)
                // =========================================================================
                file->phase = PHASE_WAL;
                std::string logPath = GetLogPath (file->path);
                // Dump dirty pages to log.
                {
                    util::SimpleFile log (
                        file->endianness,
                        logPath,
                        util::SimpleFile::ReadWrite | util::SimpleFile::Create | util::SimpleFile::Truncate);
                    log << (util::ui32)0 << (util::ui32)0 << file->size << (SizeType)file->GetPageSize ();
                    std::size_t count = file->Log (log);
                    log.Flush ();
                    log.Seek (0, SEEK_SET);
                    log << util::MAGIC32 << (util::ui32)count;
                    log.Flush ();
                }
                // At this point the log is commited and closed.
                // If we can't complete the commit (exception),
                // next time File::Open will use CommitLog
                // before opening the file.
                file->util::PageMap64::Flush (*file, clearCache);
                file->SetSize (file->size);
                file->util::File::Flush ();
                util::File::Delete (logPath);
                file->phase = PHASE_NONE;
            }
        }

        void File::Transaction::CommitLog (const std::string &path) {
            std::string logPath = GetLogPath (path);
            if (util::Path (path).Exists () && util::Path (logPath).Exists ()) {
                {
                    util::SimpleFile file (util::HostEndian, path, util::SimpleFile::ReadWrite);
                    util::ReadOnlyFile log (util::HostEndian, logPath);
                    // Magic serves two purposes. Firstly it gives us a quick
                    // check to make sure we're dealing with a log file and second,
                    // it allows us to move logs from little to big endian (and
                    // vise versa) machines for analysis and resolution.
                    util::ui32 magic;
                    log >> magic;
                    if (THEKOGANS_UTIL_LIKELY (magic == util::MAGIC32)) {
                        // Log is host endian.
                    }
                    else if (util::ByteSwap<util::GuestEndian, util::HostEndian> (magic) == util::MAGIC32) {
                        // Log is guest endian. File endianness doesn't mater as it is
                        // just being patched up with dirty tiles. Obviously it is assumed
                        // to be the same as the log endianness.
                        log.endianness = util::GuestEndian;
                    }
                    else {
                        THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                            "Corrupt log %s",
                            logPath.c_str ());
                    }
                    util::ui32 count;
                    SizeType size;
                    SizeType pageSize;
                    log >> count >> size >> pageSize;
                    OffsetType offset;
                    util::HostBuffer page (pageSize);
                    while (count-- != 0) {
                        log >> offset;
                        log.Read (page.GetDataPtr (), pageSize);
                        file.Seek (offset, SEEK_SET);
                        file.Write (page.GetDataPtr (), pageSize);
                    }
                    file.SetSize (size);
                    file.Flush ();
                }
                Delete (logPath);
            }
        }

        std::string File::Transaction::GetLogPath (const std::string &path) {
            std::string name = util::Path (path).GetFullFileName ();
            return path + "-" + util::GUID::FromBuffer (name.data (), name.size ()).ToHexString () + ".log";
        }

    } // namespace oodb
} // namespace thekogans
