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

#if !defined (__thekogans_oodb_BTreeAllocator_h)
#define __thekogans_oodb_BTreeAllocator_h

#include "thekogans/util/SpinLock.h"
#include "thekogans/oodb/Config.h"
#include "thekogans/oodb/File.h"
#include "thekogans/oodb/BTreeAllocatorBTree.h"

namespace thekogans {
    namespace oodb {

        /// \struct BTreeAllocator BTreeAllocator.h thekogans/oodb/BTreeAllocator.h
        ///
        /// \brief
        /// BTreeAllocator is a general purpose \see{File::Allocator}. It uses a hand tuned
        /// \see{BTreeAllocatorBTree} to manage the free list. It is specifically tuned and
        /// is very sensitive to the fact that blocks that straddle page boundaries (see
        /// \see{util::PageMap::pageSize}) incur a heavy performance penalty (see \see{File::Range}).
        /// Every attempt is made to avoid that.
        struct _LIB_THEKOGANS_OODB_DECL BTreeAllocator :
                public File::Allocator,
                public BTreeAllocatorBTree {
            /// \brief
            /// BTreeAllocator is an \see{File::Object}.
            THEKOGANS_OODB_DECLARE_FILE_OBJECT (BTreeAllocator)

        private:
            /// \brief
            /// Synchronization lock.
            util::SpinLock spinLock;

        public:
            /// \brief
            /// ctor.
            /// \param[in] entriesPerNode Number of entries per \see{BTree::Node}.
            /// \param[in] nodesPerPage Number of \see{BTreeAllocatorBTree::Node}s
            /// that will fit in to a \see{SlabAllocatorImpl} page.
            BTreeAllocator (
                std::size_t entriesPerNode = BTreeAllocatorBTree::DEFAULT_ENTRIES_PER_NODE,
                std::size_t nodesPerPage = BTreeAllocatorBTree::DEFAULT_NODES_PER_PAGE) :
                BTreeAllocatorBTree (this, entriesPerNode, nodesPerPage) {}

            // Allocator
            /// \brief
            /// Allocate a block.
            /// \param[in] size Size of block to allocate.
            /// \return Offset to the allocated block.
            virtual File::OffsetType Alloc (File::SizeType size) override;
            /// \brief
            /// Free a previously Alloc(ated) block.
            /// \param[in] offset Offset of block to free.
            virtual void Free (File::OffsetType offset) override;
            /// \brief
            /// Resize a block. Make it bigger or smaller.
            /// \param[in] offset Offset of \see{Block} to resize.
            /// \param[in] newSize New \see{Block} size.
            /// \param[in] moveData true == Copy the data to the new block.
            /// \return If newSize is greater than current size, return the
            /// new \see{Block} offset. If not, return the old \see{Block}
            /// offset.
            virtual File::OffsetType Realloc (
                File::OffsetType offset,
                File::SizeType newSize,
                bool moveData = true) override;

            virtual std::size_t GetFreeList (
                std::vector<File::Allocator::BlockInfo> &freeList) const override;

        private:
            File::OffsetType AllocNode ();
            void FreeNode (File::OffsetType offset);

            friend struct BTreeAllocatorBTree;
            friend struct BTreeAllocatorBTree::Node;

            /// \brief
            /// BTreeAllocator is neither copy constructable, nor assignable.
            THEKOGANS_UTIL_DISALLOW_COPY_AND_ASSIGN (BTreeAllocator)
        };

    } // namespace oodb
} // namespace thekogans

#endif // !defined (__thekogans_oodb_BTreeAllocator_h)
