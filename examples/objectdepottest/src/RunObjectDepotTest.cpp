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

#include "thekogans/oodb/File.h"
#include "thekogans/oodb/TypeDictionary.h"
#include "thekogans/oodb/BTreeAllocator.h"
#include "thekogans/oodb/BTreeRegistry.h"
#include "thekogans/oodb/SlabObjectDepot.h"
#include "thekogans/oodb/BTree.h"
#include "thekogans/oodb/Objects.h"

using namespace thekogans;

// Gentle Verification Test Suite (Step-by-Step Logic Trace)
//
// Before unleashing multi-threaded torture, run these 6 deterministic single-threaded
// checks to trace every new code path (Address, ObjectDepot, Retain/Release, and BTree)
// and verify exact reference counts and disk offsets:
//
// 1. Unshared vs. Shared Coexistence in the Same B-Tree:
// 	• Create objA (unshared—do not call AddObject) and objB (shared—call hB = depot->AddObject(objB), verify depot->GetObjectReferences(hB) == 1).
// 	• Verify objA->GetAddress().IsHandle() == false and objB->GetAddress().IsHandle() == true.
// 	• Insert both into BTree: verify depot->GetObjectReferences(hB) == 2 (1 creator + 1 B-tree), while objA stays completely absent from ObjectDepot.
// 2. Cross-Tree / Multi-Key Sharing & Lazy Reload:
// 	• Insert objB into a second B-tree (or under a second key): verify GetObjectReferences(hB) == 3.
// 	• Release the creator's initial reference (depot->ReleaseObjectReference(hB)): verify GetObjectReferences(hB) == 2.
// 	• Commit transaction, close/reopen File (or evict B-tree nodes from RAM), and look up both keys:
//    verify both resolve to the exact same in-memory Object::SharedPtr instance (ptr1.Get() == ptr2.Get()) via ObjectDepot's WeakPtr cache.
// 3. Overwrite Symmetry (Retain New Before Release Old):
// 	• Overwrite key 1 with objB itself (self-overwrite): verify GetObjectReferences(hB) stays 2 (never dips to 0 and destroys the object).
// 	• Overwrite key 1 with unshared objC: verify GetObjectReferences(hB) drops from 2 -> 1, and objC is retained via ObjectEvents.
// 4. Block Reallocation Event Routing (OnObjectAllocBlock):
// 	• Mutate objB so it grows and reallocates a new disk offset during a transaction.
// 	• Commit and reload: verify ObjectDepot updated Slot::offset without touching any B-tree Entry, and both B-trees still resolve the updated objB.
// 5. Final Reference Drop & Stale Handle Trap:
//  • Remove objB from the remaining B-tree: verify GetObjectReferences(hB) drops to 0, the slot is pushed onto freeHead
//    with incremented generation, and objB's disk block is freed in the file allocator.
//  • Verify depot->GetObject(hB) returns nullptr, depot->AddObjectReference(hB) throws, and depot->ReleaseObjectReference(hB)
//    throws—while depot->ReleaseObjectReference(Object::Handle{}) is a silent no-op.
// 6. Whole-Tree Destruction (BTree::FreeObject):
//  • Populate a B-tree with a mix of unshared objects and shared objects (also referenced elsewhere), then destroy the entire B-tree:
//    verify unshared blocks are freed, shared objects still referenced elsewhere decrement by 1 and survive, and shared objects only
//    held by that B-tree drop to 0 and free their blocks.

void RunObjectDepotTest (const std::string &dbPath) {
    {
        oodb::File::SharedPtr file = oodb::File::Create (
            util::HostEndian,
            dbPath,
            true,
            new oodb::TypeDictionary,
            new oodb::BTreeAllocator,
            new oodb::BTreeRegistry,
            new oodb::SlabObjectDepot,
            true);
        oodb::File::Registry *registry = file->GetRegistry ();
        oodb::File::ObjectDepot *objectDepot = file->GetObjectDepot ();

        oodb::File::Transaction transaction (file.Get ());

        // 1.
        auto objA = oodb::File::Object::Create<oodb::StringObject> (
            file.Get (), 0, "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA");
        THEKOGANS_UTIL_ASSERT (!objA->GetAddress ().IsHandle (), "Wrong address type on objA.");
        auto objB = oodb::File::Object::Create<oodb::StringObject> (
            file.Get (), 0, "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB");
        auto hB = objectDepot->AddObject (*objB);
        util::ui32 references = objectDepot->GetObjectReferences (hB);
        THEKOGANS_UTIL_ASSERT (references == 1, "Invalid reference count %u.", references);
        THEKOGANS_UTIL_ASSERT (objB->GetAddress ().IsHandle (), "Wrong address type on objB.");

        // 1.3
        auto treeA = oodb::File::Object::Create<oodb::BTree> (
            file.Get (), 0, oodb::StringKey::GetContext (), util::SerializableHeader (), true);
        registry->InsertValue ("treeA", treeA);
        treeA->Insert (new oodb::StringKey ("kA"), objA);
        THEKOGANS_UTIL_ASSERT (!objA->GetAddress ().IsHandle (), "Wrong address type on objA.");
        treeA->Insert (new oodb::StringKey ("kB"), objB);
        references = objectDepot->GetObjectReferences (hB);
        THEKOGANS_UTIL_ASSERT (references == 2, "Invalid reference count %u.", references);

        // 2.
        auto treeB = oodb::File::Object::Create<oodb::BTree> (
            file.Get (), 0, oodb::StringKey::GetContext (), util::SerializableHeader (), true);
        registry->InsertValue ("treeB", treeB);
        treeB->Insert (new oodb::StringKey ("kB"), objB);
        references = objectDepot->GetObjectReferences (hB);
        THEKOGANS_UTIL_ASSERT (references == 3, "Invalid reference count %u.", references);
        objectDepot->ReleaseObjectReference (hB);
        references = objectDepot->GetObjectReferences (hB);
        THEKOGANS_UTIL_ASSERT (references == 2, "Invalid reference count %u.", references);

        transaction.Commit ();
    }
    oodb::File::OffsetType objBOffset = 0;
    oodb::File::Object::Address objBAddress{0};
    {
        oodb::File::SharedPtr file = oodb::File::Open (dbPath);
        oodb::File::Registry *registry = file->GetRegistry ();
        oodb::File::ObjectDepot *objectDepot = file->GetObjectDepot ();

        // 2.3
        oodb::BTree::SharedPtr treeA = registry->GetValue ("treeA");
        oodb::StringObject::SharedPtr objAB = treeA->Find (oodb::StringKey ("kB"));
        oodb::BTree::SharedPtr treeB = registry->GetValue ("treeB");
        oodb::StringObject::SharedPtr objBB = treeB->Find (oodb::StringKey ("kB"));
        THEKOGANS_UTIL_ASSERT (objAB.Get () == objBB.Get (), "objAB != objBB.");

        oodb::File::Transaction transaction (file.Get ());

        // 3.
        util::ui32 references = objectDepot->GetObjectReferences (objAB->GetHandle ());
        bool result = treeA->InsertOrReplace (new oodb::StringKey ("kB"), objAB);
        THEKOGANS_UTIL_ASSERT (!result, "objA was not replaced.");
        THEKOGANS_UTIL_ASSERT (references == objectDepot->GetObjectReferences (objAB->GetHandle ()),
            "Invalid reference count %u.", references);
        auto objC = oodb::File::Object::Create<oodb::StringObject> (
            file.Get (), 0, "CCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCC");
        result = treeA->InsertOrReplace (new oodb::StringKey ("kB"), objC);
        references = objectDepot->GetObjectReferences (objAB->GetHandle ());
        THEKOGANS_UTIL_ASSERT (references == 1, "Invalid reference count %u.", references);

        // 4 preamble.
        objBOffset = objAB->GetOffset ();
        objBAddress = objAB->GetAddress ();
        objAB->SetValue (
            "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"
            "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"
            "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"
            "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"
            "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"
            "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB");

        transaction.Commit ();
    }
    {
        oodb::File::SharedPtr file = oodb::File::Open (dbPath);
        oodb::File::Registry *registry = file->GetRegistry ();
        oodb::File::ObjectDepot *objectDepot = file->GetObjectDepot ();

        // 4.
        auto objB = objectDepot->GetObject (objBAddress.GetHandle ());
        THEKOGANS_UTIL_ASSERT (objBOffset != objB->GetOffset (), "objBOffset == objB->GetOffset ().");
        oodb::BTree::SharedPtr treeB = registry->GetValue ("treeB");
        oodb::File::Object::SharedPtr treeBobjB = treeB->Find (oodb::StringKey ("kB"));
        THEKOGANS_UTIL_ASSERT (objB.Get () == treeBobjB.Get (), "objB != treeBobjB.");

        oodb::File::Transaction transaction (file.Get ());

        // 5.
        bool result = treeB->Remove (oodb::StringKey ("kB"));
        THEKOGANS_UTIL_ASSERT (result, "Unable to remove objB.");
        objB = objectDepot->GetObject (objBAddress.GetHandle ());
        THEKOGANS_UTIL_ASSERT (!objB, "objB is still alive.");
        try {
            objectDepot->AddObjectReference (objBAddress.GetHandle ());
            THEKOGANS_UTIL_ASSERT (false, "objB is still alive.");
        }
        catch (...) {
        }
        try {
            objectDepot->ReleaseObjectReference (objBAddress.GetHandle ());
            THEKOGANS_UTIL_ASSERT (false, "objB is still alive.");
        }
        catch (...) {
        }
        objectDepot->ReleaseObjectReference ({});

        // 6 preamble.
        for (std::size_t i = 0, count = 1000; i < count; ++i) {
            oodb::StringKey::SharedPtr k = new oodb::StringKey ("key_" + std::to_string (i));
            oodb::StringObject::SharedPtr v =
                oodb::File::Object::Create<oodb::StringObject> (
                    file.Get (), 0, "value_" + std::to_string (i));
            if ((i % 3) == 0) {
                objectDepot->AddObject (*v);
                if ((i % 5) == 0) {
                    registry->InsertValue (k->key, v);
                }
            }
            treeB->Insert (k, v);
        }

        transaction.Commit ();
    }
    {
        // 6.
        oodb::File::SharedPtr file = oodb::File::Open (dbPath);
        oodb::File::Registry *registry = file->GetRegistry ();

        oodb::File::Transaction transaction (file.Get ());
        registry->RemoveValue ("treeB");
        transaction.Commit ();
    }
    {
        // DB structural integrity check.
        oodb::File::SharedPtr verifyFile = oodb::File::Open (dbPath);
        oodb::File::HeapWalker::ValidateHeap (verifyFile.Get (),
            [] (const oodb::File::Block &block, const oodb::File::Object::BlockInfo &info, std::size_t errorCode) -> bool {
                std::cout << oodb::File::HeapWalker::errorStrings[errorCode] << " @" <<
                    block.GetOffset () << ", " << block.GetSize () << ", " << (block.IsFree () ? "free" : "allocated") << "\n";
                return true;
            });
        struct OrphanInfo {
            std::size_t count{0};
            std::size_t size{0};
        };
        util::HashedStringMapType<OrphanInfo> orphansMap;
        oodb::File::HeapWalker::CheckForOrphans (verifyFile.Get (),
            [&orphansMap] (const oodb::File::Block &block, const oodb::File::Object::BlockInfo &info, std::size_t errorCode) -> bool {
                oodb::File::ObjectRange orphanRange (block.GetFile (), block.GetOffset ());
                OrphanInfo &orphanInfo = orphansMap[orphanRange.context.type];
                ++orphanInfo.count;
                orphanInfo.size += block.GetSize ();
                return true;
            });
        for (const auto &[key, orphanInfo] : orphansMap) {
            std::cout << key.c_str () << " count: " << orphanInfo.count << " size: " << orphanInfo.size << "\n";
        }
    }
    std::cout << "done.\n";
}
