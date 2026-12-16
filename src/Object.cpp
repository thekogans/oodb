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
#if defined (THEKOGANS_OODB_TYPE_Static)
    #include "thekogans/oodb/TypeDictionary.h"
    #include "thekogans/oodb/BTreeAllocatorBTree.h"
    #include "thekogans/oodb/BTreeAllocator.h"
    #include "thekogans/oodb/BTreeRegistry.h"
    #include "thekogans/oodb/SlabObjectDepot.h"
    #include "thekogans/oodb/BTree.h"
    #include "thekogans/oodb/Objects.h"
#endif // defined (THEKOGANS_OODB_TYPE_Static)

namespace thekogans {
    namespace oodb {

        File::Object::SharedPtr File::Object::Address::Load (
                File *file,
                Subscriber<ObjectEvents> *subscriber) const {
            SharedPtr object{nullptr};
            if (THEKOGANS_UTIL_LIKELY (file != nullptr)) {
                if (IsHandle ()) {
                    object = file->GetObjectDepot ()->GetObject (GetHandle ());
                }
                else if (GetOffset () != 0) {
                    ObjectRange range (file, GetOffset ());
                    range >> object;
                    if (subscriber != nullptr) {
                        object->Producer<File::ObjectEvents>::Subscribe (*subscriber);
                    }
                }
            }
            return object;
        }

        void File::Object::Address::Retain (
                File *file,
                Object *object,
                Subscriber<ObjectEvents> *subscriber) const {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr)) {
                if (IsHandle ()) {
                    file->GetObjectDepot ()->AddObjectReference (GetHandle ());
                }
                else if (object != nullptr && subscriber != nullptr) {
                    object->Producer<ObjectEvents>::Subscribe (*subscriber);
                }
            }
        }

        void File::Object::Address::Release (
                File *file,
                Object *object,
                Subscriber<ObjectEvents> *subscriber) const {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr)) {
                if (IsHandle ()) {
                    file->GetObjectDepot ()->ReleaseObjectReference (GetHandle ());
                }
                else {
                    if (object != nullptr && subscriber != nullptr) {
                        object->Producer<ObjectEvents>::Unsubscribe (*subscriber);
                    }
                    if (object != nullptr) {
                        object->FreeBlock ();
                    }
                    else if (GetOffset () != 0) {
                        Object::Destroy (file, GetOffset ());
                    }
                }
            }
        }

        THEKOGANS_UTIL_IMPLEMENT_DYNAMIC_CREATABLE_ABSTRACT_BASE (thekogans::oodb::File::Object)

    #if defined (THEKOGANS_OODB_TYPE_Static)
        void File::Object::StaticInit () {
            File::Header::StaticInitEx ();
            oodb::TypeDictionary::StaticInitEx ();
            BTreeAllocator::StaticInitEx ();
            BTreeRegistry::StaticInitEx ();
            SlabObjectDepot::StaticInitEx ();
            BTreeAllocatorBTree::Node::StaticInitEx ();
            BTreeAllocatorBTree::StaticInitEx ();
            BTree::Node::StaticInitEx ();
            BTree::StaticInitEx ();
            StringObject::StaticInitEx ();
            StringArrayObject::StaticInitEx ();
            AddressArrayObject::StaticInitEx ();
            GUIDArrayObject::StaticInitEx ();
        }
    #endif // defined (THEKOGANS_OODB_TYPE_Static)

        void File::Object::Destroy (
                File *file,
                OffsetType offset) {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: File::Object::DestroyObject can only be "
                        "called durring transaction in progress and allocation phases (%s).",
                        File::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                ObjectRange range (file, offset);
                DeleterMapType::const_iterator it = GetDeleters ().find (range.context.type);
                if (THEKOGANS_UTIL_LIKELY (it != GetDeleters ().end ())) {
                    it->second (file, offset);
                }
                else {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Unable to locate a deleter for %s", range.context.type.c_str ());
                }
            }
        }

        void File::Object::FreeObject (
                File *file,
                OffsetType offset) {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: File::Object::FreeObject can only be "
                        "called durring transaction in progress and allocation phases (%s).",
                        File::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                file->GetAllocator ()->Free (offset);
                file->Producer<FileStructureEvents>::Produce (
                    std::bind (
                        &FileStructureEvents::OnFileOffsetDestroyed,
                        std::placeholders::_1,
                        file,
                        offset));
            }
        }

        void File::Object::SetDestroyed () {
            if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Structural Logic Error: File::Object::SetDestroyed can only be "
                    "called durring transaction in progress and allocation phases (%s).",
                    File::Transaction::phaseName[file->GetTransactionPhase ()]);
            }
            if (file != nullptr) {
                file->Producer<FileTransactionEvents>::Unsubscribe (*this);
                file->Producer<FileStructureEvents>::Unsubscribe (*this);
            }
            offset = 0;
            handle = Handle{};
            size = 0;
            destroyed = true;
        }

        void File::Object::SetDirty () {
            THEKOGANS_UTIL_ASSERT (!IsDestroyed (),
                "Calling File::Object::SetDirty on a destroyed object.");
            if (THEKOGANS_UTIL_LIKELY (file != nullptr)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: File::Object::SetDirty can only be "
                        "called durring transaction in progress and allocation phases (%s).",
                        File::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                file->Producer<FileTransactionEvents>::Subscribe (*this);
                Serializable::SetDirty ();
            }
        }

        void File::Object::Init (
                File *file_,
                OffsetType offset_) {
            THEKOGANS_UTIL_ASSERT (!IsDestroyed (),
                "Calling File::Object::Init on a destroyed object.");
            THEKOGANS_UTIL_ASSERT (file == nullptr,
                "File::Object::Init called on an already initialized object.");
            THEKOGANS_UTIL_ASSERT (file_ != nullptr,
                "File::Object::Init called with nullptr for File.");
            file = file_;
            offset = offset_;
            if (offset != 0) {
                Reload ();
            }
            else {
                SetDirty ();
            }
        }

        void File::Object::AllocBlock () {
            THEKOGANS_UTIL_ASSERT (!IsDestroyed (),
                "Calling File::Object::AllocBlock on a destroyed object.");
            if (THEKOGANS_UTIL_LIKELY (file != nullptr)) {
                std::size_t objectSize = 0;
                {
                    Range range (file, 0, 0);
                    size = Size (range);
                    util::SerializableHeader header{Type (), Version (), size};
                    objectSize = util::UI32_SIZE + range.Size (header) + size;
                }
                bool needsRealloc = true;
                if (THEKOGANS_UTIL_LIKELY (offset != 0)) {
                    SizeType currentBlockSize = Block::GetSize (file, offset);
                    needsRealloc =
                        objectSize > currentBlockSize ||
                        (objectSize < (currentBlockSize >> 1) &&
                            (currentBlockSize - objectSize) >= File::MIN_BLOCK_SIZE);
                }
                if (needsRealloc) {
                    OffsetType newOffset = file->GetAllocator ()->Realloc (offset, objectSize, false);
                    if (offset != newOffset) {
                        if (offset != 0) {
                            Producer<ObjectEvents>::Produce (
                                std::bind (
                                    &ObjectEvents::OnFileObjectFreeBlock,
                                    std::placeholders::_1,
                                    this));
                        }
                        offset = newOffset;
                        Producer<ObjectEvents>::Produce (
                            std::bind (
                                &ObjectEvents::OnFileObjectAllocBlock,
                                std::placeholders::_1,
                                this));
                    }
                }
            }
        }

        void File::Object::FreeBlock () {
            THEKOGANS_UTIL_ASSERT (!IsDestroyed (),
                "Calling File::Object::FreeBlock on a destroyed object.");
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: File::Object::FreeBlock can only be "
                        "called durring transaction in progress and allocation phases (%s).",
                        File::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                // Can't call FreeObject here. it's not virtual.
                Destroy (file, offset);
                Producer<ObjectEvents>::Produce (
                    std::bind (
                        &ObjectEvents::OnFileObjectFreeBlock,
                        std::placeholders::_1,
                        this));
                SetDestroyed ();
            }
        }

        void File::Object::Flush () {
            THEKOGANS_UTIL_ASSERT (!IsDestroyed (),
                "Calling File::Object::Flush on a destroyed object.");
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                ObjectRange range (file, offset, *this);
                Write (range);
                if (file->IsSecure ()) {
                    range.Seek (
                        util::SecureZeroMemory (range.GetDataPtr (), range.GetDataAvailable ()),
                        SEEK_CUR);
                }
            }
        }

        void File::Object::Reload () {
            THEKOGANS_UTIL_ASSERT (!IsDestroyed (),
                "Calling File::Object::Reload on a destroyed object.");
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                ObjectRange range (file, offset);
                if (THEKOGANS_UTIL_LIKELY (range.context.WeakCompare ({Type (), Version ()}))) {
                    size = range.context.size;
                    Read (range);
                }
                else {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Error reloading File::Object, header mismatch. "
                        "On disk: type %s, version " THEKOGANS_UTIL_UI64_FORMAT ". "
                        "Expecting: type %s, version " THEKOGANS_UTIL_SIZE_T_FORMAT ". ",
                        range.context.type.c_str (), range.context.version.value,
                        Type ().c_str (), Version ());
                }
            }
        }

        void File::Object::RecordReference (
                File *file,
                OffsetType offset,
                BlockMap &blockMap) {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                // Go straight to the source.
                Block block (file, offset);
                block.Read ();
                // We're collecting diagnostics here. An empty range context is appropriate.
                ObjectRange range (file, offset, true);
                auto [it, inserted] = blockMap.try_emplace (block, BlockInfo{range.context});
                if (!inserted) {
                    ++it->second.count;
                }
            }
        }

        void File::Object::OnFileTransactionCommit (
                File */*file*/,
                int phase) noexcept {
            // It shouldn't happen as SetDestroyed unsubscribes us from files events list.
            // We guard here in case we got pulled out of the list (by \see{Transaction})
            // before we were able to unsubscribe.
            if (THEKOGANS_UTIL_LIKELY (!IsDestroyed ())) {
                if (phase == File::Transaction::PHASE_ALLOC) {
                    AllocBlock ();
                }
                else if (phase == File::Transaction::PHASE_FLUSH) {
                    Flush ();
                }
            }
        }

        void File::Object::OnFileTransactionAbort (
                File */*file*/) noexcept {
            // Same reasoning applies here as in OnFileTransactionCommit above.
            if (THEKOGANS_UTIL_LIKELY (!IsDestroyed ())) {
                Reload ();
            }
        }

        _LIB_THEKOGANS_OODB_DECL File::ObjectRange & _LIB_THEKOGANS_OODB_API operator >> (
                File::ObjectRange &range,
                File::Object::SharedPtr &object) {
            if (range.factory != nullptr) {
                object = range.factory (range.parameters);
            }
            else {
                object = File::Object::CreateType (range.context.type, range.parameters);
            }
            if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                object->Init (range.GetFile (), range.GetOffset ());
            }
            else {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Unable to create %s.", range.context.type.c_str ());
            }
            return range;
        }

        File::ObjectRange::ObjectRange (
                File *file,
                File::OffsetType offset,
                bool nothrow,
                util::Allocator::SharedPtr allocator) :
                BlockRange (file, offset, true, allocator) {
            context.Clear ();
            util::ui32 magic = 0;
            try {
                *this >> magic;
            }
            catch (...) {
                if (!nothrow) {
                    throw;
                }
            }
            if (THEKOGANS_UTIL_LIKELY (magic == Object::MAGIC)) {
                try {
                    *this >> context;
                }
                catch (...) {
                    if (!nothrow) {
                        throw;
                    }
                    return;
                }
                if (THEKOGANS_UTIL_UNLIKELY (context.NeedType ()) && THEKOGANS_UTIL_LIKELY (!nothrow)) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Invalid File::Object type @" THEKOGANS_UTIL_UI64_FORMAT,
                        offset);
                }
                if (THEKOGANS_UTIL_UNLIKELY (context.NeedVersion ()) && THEKOGANS_UTIL_LIKELY (!nothrow)) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Invalid File::Object version for type %s @" THEKOGANS_UTIL_UI64_FORMAT,
                        context.type.c_str (), offset);
                }
                if (THEKOGANS_UTIL_UNLIKELY (context.size > GetDataAvailable ()) && THEKOGANS_UTIL_LIKELY (!nothrow)) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Invalid File::Object size for type %s @" THEKOGANS_UTIL_UI64_FORMAT,
                        context.type.c_str (), offset);
                }
            }
            else if (THEKOGANS_UTIL_LIKELY (!nothrow)) {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Corrupt File::Object: @" THEKOGANS_UTIL_UI64_FORMAT,
                    offset);
            }
        }

        File::ObjectRange::ObjectRange (
                File *file,
                File::OffsetType offset,
                Object &object,
                util::Allocator::SharedPtr allocator) :
                BlockRange (file, offset, false, allocator) {
            util::SerializableHeader header{object.Type (), object.Version (), object.size};
            *this << Object::MAGIC << header;
            context = header;
        }

    } // namespace oodb
} // namespace thekogans
