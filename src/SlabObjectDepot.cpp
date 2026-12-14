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

#include "thekogans/oodb/SlabObjectDepot.h"

namespace thekogans {
    namespace oodb {

        THEKOGANS_OODB_IMPLEMENT_FILE_OBJECT (
            thekogans::oodb::SlabObjectDepot,
            1,
            SlabObjectDepot::Header::SIZE)

        util::Serializer &operator >> (util::Serializer &serializer, SlabObjectDepot::Header &header) {
            serializer >> header.maxSlabs >> header.maxSlotsPerSlab >> header.slotCount >> header.freeHead >> header.slabsOffset;
            return serializer;
        }

        util::Serializer &operator << (util::Serializer &serializer, const SlabObjectDepot::Header &header) {
            serializer << header.maxSlabs << header.maxSlotsPerSlab << header.slotCount << header.freeHead << header.slabsOffset;
            return serializer;
        }

        util::Serializer &operator >> (util::Serializer &serializer, SlabObjectDepot::Slot &slot) {
            util::ui32 generation;
            util::ui32 freeNext;
            serializer >> generation >> slot.references >> slot.offset >> freeNext;
            slot.handle = {slot.handle.GetIndex (), generation};
            slot.freeNext.store (freeNext, std::memory_order_relaxed);
            slot.dirty.store (false, std::memory_order_relaxed);
            slot.dirtyNext = nullptr;
            slot.object.Reset ();
            return serializer;
        }

        util::Serializer &operator << (util::Serializer &serializer, const SlabObjectDepot::Slot &slot) {
            serializer << slot.handle.GetGeneration () << slot.references << slot.offset <<
                slot.freeNext.load (std::memory_order_relaxed);
            return serializer;
        }

        std::atomic<SlabObjectDepot::Slot *> *SlabObjectDepot::AllocSlabs () {
            std::atomic<Slot *> *slabs = new std::atomic<Slot *>[header.maxSlabs];
            for (std::size_t i = 0; i < header.maxSlabs; ++i) {
                slabs[i].store (nullptr, std::memory_order_relaxed);
            }
            return slabs;
        }

        void SlabObjectDepot::FreeSlabs () {
            if (slabs != nullptr) {
                for (std::size_t i = 0; i < header.maxSlabs; ++i) {
                    delete [] slabs[i].exchange (nullptr, std::memory_order_relaxed);
                }
                delete [] slabs;
                slabs = nullptr;
            }
        }

        SlabObjectDepot::Slot *SlabObjectDepot::GetSlab (
                util::ui32 index,
                bool existing) {
            Slot *slab = nullptr;
            if (THEKOGANS_UTIL_LIKELY (index < header.maxSlabs)) {
                slab = slabs[index].load (std::memory_order_acquire);
                if (THEKOGANS_UTIL_UNLIKELY (slab == nullptr)) {
                    util::LockGuard<util::SpinLock> guard (spinLock);
                    slab = slabs[index].load (std::memory_order_relaxed);
                    if (THEKOGANS_UTIL_LIKELY (slab == nullptr)) {
                        if (!existing || header.slabs[index] != 0) {
                            slab = new Slot[header.maxSlotsPerSlab];
                            util::ui32 baseIndex = index << slabShift;
                            if (header.slabs[index] == 0) {
                                header.slabs[index] = file->GetAllocator ()->Alloc (Slot::SIZE * header.maxSlotsPerSlab);
                                dirtySlabs.push_back (index);
                                File::BlockRange range (file, header.slabs[index], false);
                                for (util::ui32 i = 0; i < header.maxSlotsPerSlab; ++i) {
                                    range << slab[i];
                                    slab[i].handle = {baseIndex++, slab[i].handle.GetGeneration ()};
                                }
                                SetDirty ();
                            }
                            else {
                                File::BlockRange range (file, header.slabs[index]);
                                for (util::ui32 i = 0; i < header.maxSlotsPerSlab; ++i) {
                                    range >> slab[i];
                                    slab[i].handle = {baseIndex++, slab[i].handle.GetGeneration ()};
                                }
                            }
                            slabs[index].store (slab, std::memory_order_release);
                        }
                    }
                }
            }
            return slab;
        }

        SlabObjectDepot::Slot *SlabObjectDepot::GetSlot (
                util::ui32 index,
                bool existing) {
            if (THEKOGANS_UTIL_LIKELY (index < slotCount.load (std::memory_order_acquire))) {
                Slot *slab = GetSlab (index >> slabShift, existing);
                if (THEKOGANS_UTIL_LIKELY (slab != nullptr)) {
                    return &slab[index & slabMask];
                }
            }
            return nullptr;
        }

        SlabObjectDepot::Slot *SlabObjectDepot::AllocSlot () {
            File::Object::Handle head = freeHead.load (std::memory_order_acquire);
            while (head.GetIndex () != 0) {
                Slot *slot = GetSlot (head.GetIndex (), false);
                Object::Handle desired{slot->freeNext.load (std::memory_order_relaxed), head.GetGeneration () + 1};
                if (freeHead.compare_exchange_weak (
                        head, desired,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    slot->freeNext.store (0, std::memory_order_relaxed);
                    return slot;
                }
            }
            util::ui32 index = slotCount.load (std::memory_order_acquire);
            while (index < maxSlots) {
                if (slotCount.compare_exchange_weak (
                        index,
                        index + 1,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    return GetSlot (index, false);
                }
            }
            return nullptr;
        }

        void SlabObjectDepot::FreeSlot (Slot *slot) noexcept {
            slot->handle.IncGeneration ();
            slot->references = 0;
            slot->offset = 0;
            slot->object.Reset ();
            MarkSlotDirty (slot);
            File::Object::Handle head = freeHead.load (std::memory_order_acquire);
            while (true) {
                slot->freeNext.store (head.GetIndex (), std::memory_order_relaxed);
                Object::Handle desired{slot->handle.GetIndex (), head.GetGeneration () + 1};
                if (freeHead.compare_exchange_weak (
                        head, desired,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    return;
                }
            }
        }

        void SlabObjectDepot::MarkSlotDirty (Slot *slot) noexcept {
            if (!slot->dirty.exchange (true, std::memory_order_acq_rel)) {
                Slot *head = dirtyHead.load (std::memory_order_relaxed);
                do {
                    slot->dirtyNext = head;
                } while (!dirtyHead.compare_exchange_weak (
                        head, slot,
                        std::memory_order_release,
                        std::memory_order_relaxed));
                SetDirty ();
            }
        }

        void SlabObjectDepot::GetDirtySlots (std::vector<Slot *> &slots) {
            slots.clear ();
            Slot *curr = dirtyHead.exchange (nullptr, std::memory_order_acquire);
            while (curr != nullptr) {
                slots.push_back (curr);
                Slot *next = curr->dirtyNext;
                curr->dirty.store (false, std::memory_order_release);
                curr->dirtyNext = nullptr;
                curr = next;
            }
            std::sort (slots.begin (), slots.end (),
                [] (const Slot *a, const Slot *b) noexcept {
                    return a->handle.GetIndex () < b->handle.GetIndex ();
                });
            dirty.store (false, std::memory_order_relaxed);
        }

        // Private to ObjectDepot (friended to  maintenance)
        void SlabObjectDepot::PurgeDeadSlots (const BlockMap &allocatedBlockMap) {
            const util::ui32 count = slotCount.load (std::memory_order_relaxed);
            for (util::ui32 i = 1; i < count; ++i) {
                Slot *slot = GetSlot (i, true);
                if (slot != nullptr && slot->references > 0) {
                    // Check if the underlying offset is missing from valid allocated blocks
                    if (slot->offset == 0 || allocatedBlockMap.find (
                            File::Block (file, slot->offset)) == allocatedBlockMap.end ()) {
                        FreeSlot (slot); // Bumps generation, resets offset/references, pushes to freeHead without calling DestroyObject
                    }
                }
            }
        }

        File::Object::Handle SlabObjectDepot::AddObject (Object::SharedPtr object) {
            if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: SlabObjectDepot::AddObject can "
                        "only be called during transaction in progress and allocation phases (%s).",
                        File::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                File::Object::Handle handle = object->GetHandle ();
                if (THEKOGANS_UTIL_LIKELY (handle)) {
                    AddObjectReference (handle);
                    return handle;
                }
                else {
                    Slot *slot = AllocSlot ();
                    if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                        util::LockGuard<util::SpinLock> guard (slot->spinLock);
                        slot->references = 1;
                        slot->offset = object->GetOffset ();
                        slot->object.Reset (object.Get ());
                        SetObjectHandle (*object, slot->handle);
                        object->Producer<ObjectEvents>::Subscribe (*this);
                        MarkSlotDirty (slot);
                        return object->GetHandle ();
                    }
                }
            }
            return {};
        }

        File::Object::SharedPtr SlabObjectDepot::GetObject (Object::Handle handle) {
            Slot *slot = GetSlot (handle.GetIndex (), true);
            if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                util::LockGuard<util::SpinLock> guard (slot->spinLock);
                if (THEKOGANS_UTIL_LIKELY (slot->handle.GetGeneration () == handle.GetGeneration ())) {
                    if (auto existing = slot->object.GetSharedPtr ()) {
                        return existing;
                    }
                    File::Object::SharedPtr object;
                    if (slot->offset != 0) {
                        File::ObjectRange range (file, slot->offset);
                        range >> object;
                        if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                            SetObjectHandle (*object, handle);
                            object->Producer<ObjectEvents>::Subscribe (*this);
                            slot->object = object;
                        }
                    }
                    return object;
                }
            }
            return nullptr;
        }

        util::ui32 SlabObjectDepot::GetObjectReferences (File::Object::Handle handle) {
            if (THEKOGANS_UTIL_LIKELY (handle)) {
                Slot *slot = GetSlot (handle.GetIndex (), true);
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    util::LockGuard<util::SpinLock> guard (slot->spinLock);
                    if (slot->handle.GetGeneration () == handle.GetGeneration ()) {
                        return slot->references;
                    }
                    else {
                        THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                            "Structural Logic Error: Stale handle generation (%u != %u) for slot %u.",
                            handle.GetGeneration (), slot->handle.GetGeneration (), handle.GetIndex ());
                    }
                }
                else {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Invalid handle passed to GetObjectReferences (%u, %u).",
                        handle.GetGeneration (), handle.GetIndex ());
                }
            }
            return 0;
        }

        void SlabObjectDepot::AddObjectReference (Object::Handle handle) {
            if (THEKOGANS_UTIL_LIKELY (handle)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: SlabObjectDepot::AddSharedRef can only be "
                        "called during transaction in progress and allocation phases (%s).",
                        File::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                Slot *slot = GetSlot (handle.GetIndex (), true);
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    util::LockGuard<util::SpinLock> guard (slot->spinLock);
                    if (THEKOGANS_UTIL_LIKELY (slot->handle.GetGeneration () == handle.GetGeneration ())) {
                        if (slot->references > 0) {
                            ++slot->references;
                            MarkSlotDirty (slot);
                        }
                        else {
                            THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                                "Structural Logic Error: Attempting to add reference to unallocated slot (%u, %u).",
                                handle.GetIndex (), handle.GetGeneration ());
                        }
                    }
                    else {
                        THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                            "Structural Logic Error: Stale handle generation (%u != %u) for slot %u.",
                            handle.GetGeneration (), slot->handle.GetGeneration (), handle.GetIndex ());
                    }
                }
                else {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Invalid handle passed to AddObjectReference (%u, %u).",
                        handle.GetGeneration (), handle.GetIndex ());
                }
            }
        }

        void SlabObjectDepot::ReleaseObjectReference (Object::Handle handle) {
            if (THEKOGANS_UTIL_LIKELY (handle)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: SlabObjectDepot::ReleaseSharedRef can only be "
                        "called during transaction in progress and allocation phases (%s).",
                        File::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                File::OffsetType offset{0};
                Slot *slot = GetSlot (handle.GetIndex (), true);
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    util::LockGuard<util::SpinLock> guard (slot->spinLock);
                    if (THEKOGANS_UTIL_LIKELY (slot->handle.GetGeneration () == handle.GetGeneration ())) {
                        THEKOGANS_UTIL_ASSERT (slot->references > 0, "Underflow in ReleaseReference.");
                        if (slot->references > 0) {
                            if (--slot->references == 0) {
                                offset = slot->offset;
                                FreeSlot (slot);
                            }
                            else {
                                MarkSlotDirty (slot);
                            }
                        }
                        else {
                            THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                                "Structural Logic Error: Attempting to release reference on an unallocated slot (%u, %u).",
                                handle.GetIndex (), handle.GetGeneration ());
                        }
                    }
                    else {
                        THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                            "Structural Logic Error: Stale handle generation (%u != %u) for slot %u.",
                            handle.GetGeneration (), slot->handle.GetGeneration (), handle.GetIndex ());
                    }
                }
                else {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Invalid handle passed to ReleaseObjectReference (%u, %u).",
                        handle.GetGeneration (), handle.GetIndex ());
                }
                if (offset != 0) {
                    Object::DestroyObject (file, offset);
                }
            }
        }

        bool SlabObjectDepot::IsHandleValid (Object::Handle handle) {
            if (handle) {
                Slot *slot = GetSlot (handle.GetIndex (), true);
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    util::LockGuard<util::SpinLock> guard (slot->spinLock);
                    return slot->handle.GetGeneration () == handle.GetGeneration () && slot->references > 0;
                }
            }
            return false;
        }

        void SlabObjectDepot::Read (util::Serializer &serializer) {
            util::ui32 magic;
            serializer >> magic;
            if (magic == util::MAGIC32) {
                if (header.slabsOffset == 0) {
                    FreeSlabs ();
                }
                serializer >> header;
                maxSlots = header.maxSlabs * header.maxSlotsPerSlab;
                slabShift = util::countr_zero (header.maxSlotsPerSlab);
                slabMask = (1u << slabShift) - 1;
                slotCount.store (header.slotCount, std::memory_order_relaxed);
                freeHead.store ({header.freeHead, 0}, std::memory_order_relaxed);
                if (slabs == nullptr) {
                    if (header.slabsOffset != 0) {
                        header.slabs.resize (header.maxSlabs);
                        File::BlockRange range (file, header.slabsOffset);
                        for (util::ui32 i = 0; i < header.maxSlabs; ++i) {
                            range >> header.slabs[i];
                        }
                    }
                    else {
                        header.slabs.assign (header.maxSlabs, 0);
                    }
                    slabs = AllocSlabs ();
                }
                else {
                    for (util::ui32 slabIndex : dirtySlabs) {
                        header.slabs[slabIndex] = 0;
                    }
                    std::vector<Slot *> dirtySlots;
                    GetDirtySlots (dirtySlots);
                    for (Slot *slot : dirtySlots) {
                        util::ui32 slabIndex = slot->handle.GetIndex () >> slabShift;
                        if (header.slabs[slabIndex] != 0) {
                            util::ui32 slotIndex = slot->handle.GetIndex () & slabMask;
                            File::Range range (
                                file, header.slabs[slabIndex] + Slot::SIZE * slotIndex, Slot::SIZE);
                            range >> *slot;
                        }
                    }
                    for (util::ui32 slabIndex : dirtySlabs) {
                        delete [] slabs[slabIndex].exchange (nullptr, std::memory_order_relaxed);
                    }
                    dirtySlabs.clear ();
                }
            }
        }

        void SlabObjectDepot::Write (util::Serializer &serializer) {
            if (!dirtySlabs.empty ()) {
                std::sort (dirtySlabs.begin (), dirtySlabs.end ());
                for (util::ui32 slabIndex : dirtySlabs) {
                    File::Range range (
                        file,
                        header.slabsOffset + File::OffsetTypeSize * slabIndex,
                        File::OffsetTypeSize,
                        false);
                    range << header.slabs[slabIndex];
                }
                dirtySlabs.clear ();
            }
            std::vector<Slot *> dirtySlots;
            GetDirtySlots (dirtySlots);
            for (Slot *slot : dirtySlots) {
                // Free abandoned slot.
                if (slot->references > 0 && slot->offset == 0) {
                    slot->handle.IncGeneration ();
                    slot->references = 0;
                    slot->object.Reset ();
                    slot->freeNext = freeHead.load (std::memory_order_relaxed).GetIndex ();
                    freeHead.store ({slot->handle.GetIndex (), 0}, std::memory_order_relaxed);
                }
                util::ui32 slabIndex = slot->handle.GetIndex () >> slabShift;
                util::ui32 slotIndex = slot->handle.GetIndex () & slabMask;
                File::Range range (
                    file, header.slabs[slabIndex] + Slot::SIZE * slotIndex, Slot::SIZE, false);
                range << *slot;
            }
            header.slotCount = slotCount.load (std::memory_order_relaxed);
            header.freeHead = freeHead.load (std::memory_order_relaxed).GetIndex ();
            serializer << util::MAGIC32 << header;
        }

        void SlabObjectDepot::FreeObject (
                File *file,
                File::OffsetType offset) {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                File::ObjectRange range (file, offset);
                Header header;
                range >> header;
                {
                    File::BlockRange range (file, header.slabsOffset);
                    for (util::ui32 i = 0; i < header.maxSlabs; ++i) {
                        File::OffsetType slabOffset;
                        range >> slabOffset;
                        file->GetAllocator ()->Free (slabOffset);
                    }
                }
                file->GetAllocator ()->Free (header.slabsOffset);
                File::Object::FreeObject (file, offset);
            }
        }

        void SlabObjectDepot::SetDirty () {
            if (!dirty.exchange (true, std::memory_order_acq_rel)) {
                File::Object::SetDirty ();
            }
        }

        void SlabObjectDepot::AllocBlock () {
            Object::AllocBlock ();
            if (header.slabsOffset == 0) {
                header.slabsOffset = file->GetAllocator ()->Alloc (
                    header.maxSlabs * File::OffsetTypeSize);
                File::BlockRange range (file, header.slabsOffset, false);
                for (util::ui32 i = 0; i < header.maxSlabs; ++i) {
                    range << header.slabs[i];
                }
                dirtySlabs.clear ();
            }
        }

        void SlabObjectDepot::GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) {
            File::Object::GetBlockMap (allocatedBlockMap, referencedBlockMap);
            RecordReference (file, header.slabsOffset, allocatedBlockMap);
            for (util::ui32 i = 0; i < header.maxSlabs; ++i) {
                if (header.slabs[i] != 0) {
                    RecordReference (file, header.slabs[i], allocatedBlockMap);
                }
            }
        }

        void SlabObjectDepot::OnFileObjectAllocBlock (Object::SharedPtr object) noexcept {
            if (object != nullptr) {
                File::Object::Handle handle = object->GetHandle ();
                if (THEKOGANS_UTIL_LIKELY (handle)) {
                    Slot *slot = GetSlot (handle.GetIndex (), true);
                    if (slot != nullptr) {
                        util::LockGuard<util::SpinLock> guard (slot->spinLock);
                        if (slot->handle.GetGeneration () == handle.GetGeneration ()) {
                            slot->offset = object->GetOffset ();
                            MarkSlotDirty (slot);
                        }
                    }
                }
            }
        }

    } // namespace oodb
} // namespace thekogans
