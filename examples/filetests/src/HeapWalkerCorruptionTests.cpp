#include <thekogans/util/Path.h>
#include <thekogans/util/File.h>
#include <thekogans/oodb/TypeDictionary.h>
#include <thekogans/oodb/BTreeAllocator.h>
#include <thekogans/oodb/BTreeRegistry.h>
#include <thekogans/oodb/SlabObjectDepot.h>

using namespace thekogans;

// Helper: runs ValidateHeap + CheckForOrphans and returns true if expectedError was observed
bool ExpectHeapError (
        oodb::File *file,
        std::size_t expectedError) {
    bool sawExpected = false;
    oodb::File::HeapWalker::ValidateHeap (file,
        [&] (const oodb::File::Block &, const oodb::File::Object::BlockInfo &, std::size_t err) -> bool {
            if (err == expectedError) {
                sawExpected = true;
            }
            return true;
        });
    if (!sawExpected) {
        oodb::File::HeapWalker::CheckForOrphans (file,
            [&] (const oodb::File::Block &, const oodb::File::Object::BlockInfo &, std::size_t err) -> bool {
                if (err == expectedError) {
                    sawExpected = true;
                }
                return true;
            });
    }
    return sawExpected;
}

void RunHeapWalkerCorruptionTests (const std::string &baseDir) {
    // Helper lambda to create a valid baseline file with 3 adjacent blocks (b1, b2, b3)
    // and optional secure=true mode.
    struct Baseline {
        oodb::File::SharedPtr file;
        oodb::File::OffsetType b1{0};
        oodb::File::OffsetType b2{0};
        oodb::File::OffsetType b3{0};
    };
    auto makeBaseline = [&] (const std::string &name, bool secure = false) -> Baseline {
        const std::string path = util::MakePath (baseDir, name);
        if (util::Path (path).Exists ()) {
            util::File::Delete (path);
        }
        Baseline b;
        b.file = oodb::File::Create (
            util::HostEndian, path, secure,
            new oodb::TypeDictionary,
            new oodb::BTreeAllocator,
            new oodb::BTreeRegistry,
            new oodb::SlabObjectDepot,
            true);
        oodb::File::Transaction tx (b.file.Get ());
        b.b1 = b.file->GetAllocator ()->Alloc (256);
        b.b2 = b.file->GetAllocator ()->Alloc (256);
        b.b3 = b.file->GetAllocator ()->Alloc (256);
        tx.Commit ();
        return b;
    };

    // Case 1: ERROR_FREE_BLOCK_0
    {
        auto b = makeBaseline ("corrupt_free_block_0.db");
        oodb::File::Block block0 (b.file.Get (), oodb::File::Block::BLOCK_0_OFFSET);
        block0.Read ();
        block0.SetFree (true);
        block0.Write ();
        THEKOGANS_UTIL_ASSERT (
            ExpectHeapError (b.file.Get (), oodb::File::HeapWalker::ERROR_FREE_BLOCK_0),
            "Failed to detect ERROR_FREE_BLOCK_0!");
    }

    // Case 2: ERROR_TWO_CONSECUTIVE_FREE_BLOCKS & ERROR_BLOCK_MISSING_FROM_FREE_LIST
    {
        auto b = makeBaseline ("corrupt_consecutive_free.db");
        {
            oodb::File::Transaction tx (b.file.Get ());
            b.file->GetAllocator ()->Free (b.b1);
            tx.Commit ();
        }
        // Mark adjacent b2 free directly on disk without coalescing or inserting into free list
        oodb::File::Block blk2 (b.file.Get (), b.b2);
        blk2.Read ();
        blk2.SetFree (true);
        blk2.Write ();
        THEKOGANS_UTIL_ASSERT (
            ExpectHeapError (b.file.Get (), oodb::File::HeapWalker::ERROR_TWO_CONSECUTIVE_FREE_BLOCKS),
            "Failed to detect ERROR_TWO_CONSECUTIVE_FREE_BLOCKS!");
        THEKOGANS_UTIL_ASSERT (
            ExpectHeapError (b.file.Get (), oodb::File::HeapWalker::ERROR_BLOCK_MISSING_FROM_FREE_LIST),
            "Failed to detect ERROR_BLOCK_MISSING_FROM_FREE_LIST!");
    }

    // Case 3: ERROR_GARBAGE_IN_PAYLOAD (on secure = true file)
    {
        auto b = makeBaseline ("corrupt_garbage_payload.db", true /* secure */);
        {
            oodb::File::Transaction tx (b.file.Get ());
            b.file->GetAllocator ()->Free (b.b2);
            tx.Commit ();
        }
        // Scrawl a non-poison byte into freed b2's payload
        oodb::File::Range range (b.file.Get (), b.b2, 16, false);
        util::ui8 garbage = 0xDE;
        range.Write (&garbage, 1);
        THEKOGANS_UTIL_ASSERT (
            ExpectHeapError (b.file.Get (), oodb::File::HeapWalker::ERROR_GARBAGE_IN_PAYLOAD),
            "Failed to detect ERROR_GARBAGE_IN_PAYLOAD!");
    }

    // Case 4: ERROR_FREE_LAST_BLOCK
    {
        auto b = makeBaseline ("corrupt_free_last.db");
        oodb::File::Block blk3 (b.file.Get (), b.b3);
        blk3.Read ();
        blk3.SetFree (true);
        blk3.Write ();
        THEKOGANS_UTIL_ASSERT (
            ExpectHeapError (b.file.Get (), oodb::File::HeapWalker::ERROR_FREE_LAST_BLOCK),
            "Failed to detect ERROR_FREE_LAST_BLOCK!");
    }

    // Case 5: ERROR_ORPHAN_BLOCK (allocated block b1/b2/b3 not referenced by any BTree/Object)
    {
        auto b = makeBaseline ("corrupt_orphan_block.db");
        THEKOGANS_UTIL_ASSERT (
            ExpectHeapError (b.file.Get (), oodb::File::HeapWalker::ERROR_ORPHAN_BLOCK),
            "Failed to detect ERROR_ORPHAN_BLOCK!");
    }

    // Case 6: ERROR_TRUNCATED_BLOCK (shrink underlying OS file mid-block)
    {
        const std::string path = util::MakePath (baseDir, "corrupt_truncated.db");
        {
            auto b = makeBaseline ("corrupt_truncated.db");
        } // close oodb::File
        util::SimpleFile rawFile (util::HostEndian, path, util::SimpleFile::ReadWrite);
        rawFile.SetSize (rawFile.GetSize () - 16);
        rawFile.Close ();
        try {
            oodb::File::SharedPtr reopened = oodb::File::Open (path);
        }
        catch (const oodb::File::Block::Exception &ex) {
            THEKOGANS_UTIL_ASSERT (
                ex.GetErrorCode () == oodb::File::Block::Exception::CORRUPT_FOOTER,
                "Failed to detect ERROR_TRUNCATED_BLOCK!");
        }
    }
}
