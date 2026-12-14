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

#include <atomic>
#include <vector>
#include "thekogans/oodb/Config.h"
#include "thekogans/util/Types.h"
#include "thekogans/util/SpinLock.h"
#include "thekogans/oodb/File.h"

namespace thekogans {
    namespace oodb {

        struct _LIB_THEKOGANS_OODB_DECL SlabObjectDepot :
                public File::ObjectDepot,
                public File::Object,
                public Subscriber<File::ObjectEvents> {
            THEKOGANS_OODB_DECLARE_TRANSACTED_FILE_OBJECT (SlabObjectDepot)

            static constexpr ui32 DEFAULT_MAX_SLABS = 1024;
            static constexpr ui32 DEFAULT_MAX_SLOTS_PER_SLAB = 1024;

        private:
            struct Header {
                ui32 maxSlabs{DEFAULT_MAX_SLABS};
                ui32 maxSlotsPerSlab{DEFAULT_MAX_SLOTS_PER_SLAB};
                ui32 slotCount{1};
                ui32 freeHead{0};
                File::OffsetType slabsOffset{0};
                std::vector<File::OffsetType> slabs;

                Header (
                    ui32 maxSlabs_ = DEFAULT_MAX_SLABS,
                    ui32 maxSlotsPerSlab_ = DEFAULT_MAX_SLOTS_PER_SLAB) :
                    maxSlabs (maxSlabs_),
                    maxSlotsPerSlab (maxSlotsPerSlab_),
                    slabs (maxSlabs, 0) {}

                static constexpr std::size_t SIZE =
                    UI32_SIZE +                     // magic
                    UI32_SIZE +                     // maxSlabs
                    UI32_SIZE +                     // maxSlotsPerSlab
                    UI32_SIZE +                     // slotCount
                    UI32_SIZE +                     // freeHead
                    File::OffsetTypeSize; // slabsOffset
            } header;

            friend Serializer &operator >> (Serializer &serializer, Header &header);
            friend Serializer &operator << (Serializer &serializer, const Header &header);

            struct alignas(64) Slot {
                File::Object::Handle handle{0}; // Immutable once initialized
                ui32 references{0};
                File::OffsetType offset{0};
                std::atomic<ui32> freeNext{0};            // Treiber freelist link
                std::atomic<bool> dirty{false};           // Dirty-list claim gate
                Slot *dirtyNext{nullptr};                 // Intrusive dirty-list link
                File::Object::WeakPtr object;   // Single-owner weak reference
                SpinLock spinLock;                        // Per-slot object lifetime lock

                static constexpr std::size_t SIZE = UI32_SIZE + UI32_SIZE + UI64_SIZE + UI32_SIZE;
            };

            friend Serializer &operator >> (Serializer &serializer, Slot &slot);
            friend Serializer &operator << (Serializer &serializer, const Slot &slot);

            ui32 maxSlots;
            ui32 slabShift;
            ui32 slabMask;
            std::atomic<ui32> slotCount{1};
            std::atomic<File::Object::Handle> freeHead{};
            std::atomic<Slot *> *slabs{nullptr};
            std::vector<ui32> dirtySlabs;
            std::atomic<Slot *> dirtyHead{nullptr};
            std::atomic<bool> dirty{false};
            SpinLock spinLock;

            std::atomic<Slot *> *AllocSlabs ();
            void FreeSlabs ();
            Slot *GetSlab (
                ui32 index,
                bool existing);
            Slot *GetSlot (
                ui32 index,
                bool existing);
            Slot *AllocSlot ();
            void FreeSlot (Slot *slot) noexcept;
            void MarkSlotDirty (Slot *slot) noexcept;
            void GetDirtySlots (std::vector<Slot *> &slots);
            void PurgeDeadSlots (const BlockMap &allocatedBlockMap);

        public:
            SlabObjectDepot (
                ui32 maxSlabs = DEFAULT_MAX_SLABS,
                ui32 maxSlotsPerSlab = DEFAULT_MAX_SLOTS_PER_SLAB) :
                header (maxSlabs, Align (maxSlotsPerSlab)),
                maxSlots (header.maxSlabs * header.maxSlotsPerSlab),
                slabShift (countr_zero (header.maxSlotsPerSlab)),
                slabMask ((1u << slabShift) - 1),
                slabs (AllocSlabs ()) {}
            ~SlabObjectDepot () {
                FreeSlabs ();
            }

            // File::ObjectDepot
            virtual File::Object::Handle AddObject (File::Object::SharedPtr object) override;
            virtual File::Object::SharedPtr GetObject (File::Object::Handle handle) override;
            virtual ui32 GetObjectReferences (File::Object::Handle handle) override;
            virtual void AddObjectReference (File::Object::Handle handle) override;
            virtual void ReleaseObjectReference (File::Object::Handle handle) override;
            virtual bool IsHandleValid (Object::Handle handle) override;

            // Serializable
            virtual void Read (Serializer &serializer) override;
            virtual void Write (Serializer &serializer) override;

            // File::Object
            static void FreeObject (
                File *file,
                File::OffsetType offset);
            virtual void SetDirty () override;
            virtual void AllocBlock () override;
            virtual void GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) override;

            // Subscriber<File::ObjectEvents>
            virtual void OnFileObjectAllocBlock (
                File::Object::SharedPtr object) noexcept override;
        };

    } // namespace oodb
} // namespace thekogans
