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

#include <unordered_set>
#include "thekogans/util/Exception.h"
#include "thekogans/oodb/File.h"
#include "thekogans/oodb/BTreeAllocator.h"

namespace thekogans {
    namespace oodb {

        THEKOGANS_OODB_IMPLEMENT_FILE_OBJECT (thekogans::oodb::BTreeAllocator, 1, 0)

        File::OffsetType BTreeAllocator::Alloc (File::SizeType size) {
            if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Structural Logic Error: Blocks can only be allocated during transaction "
                    "in progress and allocation phases (%s).",
                    File::Transaction::phaseName[file->GetTransactionPhase ()]);
            }
            File::OffsetType offset = 0;
            if (THEKOGANS_UTIL_LIKELY (size > 0)) {
                if (THEKOGANS_UTIL_UNLIKELY (size < File::MIN_USER_DATA_SIZE)) {
                    size = File::MIN_USER_DATA_SIZE;
                }
                util::LockGuard<util::SpinLock> guard (spinLock);
                BTreeAllocatorBTree::Key result;
                if (size <= nodeBlockSize && header.freeNodeOffset != 0) {
                    result.size = nodeBlockSize;
                    result.offset = header.freeNodeOffset;
                    File::Block block (file, header.freeNodeOffset);
                    block.Read ();
                    if (block.IsFree () && block.IsAllocatorBlock ()) {
                        File::Range range (file, header.freeNodeOffset, File::OffsetTypeSize);
                        range >> header.freeNodeOffset;
                        SetDirty ();
                    }
                    else {
                        THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                            "Heap corruption @" THEKOGANS_UTIL_UI64_FORMAT
                            ", expecting a free BTreeAllocatorBTree::Node block.",
                            header.freeNodeOffset);
                    }
                }
                else {
                    // Else look for a free block large enough to satisfy the request.
                    result = Find ({size, 0});
                    if (result.offset != 0) {
                        // Got it!
                        assert (result.size >= size);
                        Remove (result);
                    }
                }
                // If we got a block see if it's too big.
                if (result.offset != 0) {
                    // Got it!
                    assert (result.size >= size);
                    // If the block we got is bigger than we need, split it.
                    //
                    // we need to go from:
                    //
                    //               |---------------------- result.size ---------------------|
                    // -----+--------+---------------+----------------------------------------+--------+-----
                    //      | header |               |                                        | footer |
                    // -----+--------+---------------+----------------------------------------+--------+-----
                    //               |               |
                    //         result.offset         |
                    //                         page boundary
                    //
                    // to: Where we avoid straddling a page boundary...
                    //
                    //               |---------------------- result.size ---------------------|
                    // -----+--------+------+--------+--------+------+--------+--------+------+--------+-----
                    //      | header | prev | footer | header | size | footer | header | next | footer |
                    // -----+--------+------+--------+--------+------+--------+--------+------+--------+-----
                    //               |-- remainder --|        |                        |
                    //          filler block         | page aligned block         free block
                    //               |               |
                    //          result.offset  page boundary
                    //
                    // File::OffsetType pageOffset = result.offset & file->GetPageMask ();
                    // File::SizeType remainder = file->GetPageSize () - pageOffset;
                    // prev.offset = result.offset;
                    // prev.size = remainder - Block::HEADER_SIZE;
                    //
                    // or to: ...where we potentially straddle a page boundary.
                    //
                    //               |------------ result.size ------------|
                    // -----+--------+------+----+----+--------+-----------+--------+-----
                    //      | header | size | foo|ter | header | next.size | footer |
                    // -----+--------+------+----+----+--------+-----------+--------+-----
                    //               |           |             |
                    //         result.offset     |        next.offset
                    //                     page boundary
                    //
                    // next.offset = result.offset + size + Block::SIZE;
                    // next.size = result.size - size - Block::SIZE;
                    File::SizeType remainder = result.size - size;
                    if (remainder >= File::MIN_BLOCK_SIZE) {
                        // Check to see if the block would straddle a page boundary...
                        File::OffsetType pageOffset = result.offset & file->GetPageMask ();
                        if (THEKOGANS_UTIL_UNLIKELY (pageOffset + size + File::Block::HEADER_SIZE > file->GetPageSize ())) {
                            // ...it would. Now check to see if the block would fit aligned...
                            remainder = file->GetPageSize () - pageOffset;
                            if (remainder >= File::MIN_BLOCK_SIZE && result.size >= remainder + size) {
                                // ...it would. Add a filler block.
                                File::Block prev (
                                    file,
                                    result.offset,
                                    File::Block::FLAGS_FREE,
                                    remainder - File::Block::SIZE);
                                prev.Write ();
                                Insert ({prev.GetSize (), prev.GetOffset ()});
                                // Adjust result to account for the filler block so that downstream
                                // calculations have the right values.
                                result.size -= remainder;
                                result.offset += remainder;
                            }
                        }
                        // We get our offset here, potentially adjusted by the filler block above.
                        offset = result.offset;
                        // We check to see if there's enough remaining after allocation to split the block...
                        remainder = result.size - size;
                        if (THEKOGANS_UTIL_LIKELY (remainder >= File::MIN_BLOCK_SIZE)) {
                            // ...there is. Add a free block.
                            File::Block next (
                                file,
                                result.offset + size + File::Block::SIZE,
                                File::Block::FLAGS_FREE,
                                remainder - File::Block::SIZE);
                            if (THEKOGANS_UTIL_LIKELY (!next.IsLast ())) {
                                next.Write ();
                                Insert ({next.GetSize (), next.GetOffset ()});
                            }
                            else {
                                ShrinkFile (file, File::Block::SIZE + next.GetSize ());
                            }
                        }
                        else {
                            // ...otherwise adjust size to reflect true free block size.
                            size = result.size;
                        }
                    }
                    else {
                        // Take on the characteristics of result so that block.Write
                        // bolow does it's job.
                        offset = result.offset;
                        size = result.size;
                    }
                }
                else {
                    // Guard against overflow (as unlikely as that sounds).
                    if (THEKOGANS_UTIL_UNLIKELY (
                            file->GetMaxOffset () - file->GetSizeEx () < size + File::Block::SIZE)) {
                        return 0;
                    }
                    // If not, we need to grow the file.
                    // Do your best to not straddle a page boundary.
                    // Ranges that straddle page boundaries incur an
                    // allocation/copy/deallocation penalty.
                    // Calculate the remainder left in the last page.
                    File::SizeType remainder = file->GetPageSize () - (file->GetSizeEx () & file->GetPageMask ());
                    // If we don't fit in to remainder and, if the remainder
                    // can be turned in to another block and we fit into one
                    // page, all is well. Go ahead and create a spacer block
                    // and align us with a page boundary. Otherwise, because
                    // there can be no gaps between blocks, we will straddle
                    // a page boundary.
                    if (THEKOGANS_UTIL_UNLIKELY (remainder < size + File::Block::SIZE) &&
                            remainder >= File::MIN_BLOCK_SIZE &&
                            size <= (file->GetPageSize () - File::Block::SIZE)) {
                        File::Block prev (
                            file,
                            GrowFile (file, remainder),
                            File::Block::FLAGS_FREE,
                            remainder - File::Block::SIZE);
                        prev.Write ();
                        Insert ({prev.GetSize (), prev.GetOffset ()});
                        if (file->IsSecure ()) {
                            File::Range range (file, prev.GetOffset (), prev.GetSize (), false);
                            range.Seek (
                                util::SecureZeroMemory (range.GetDataPtr (), range.GetDataAvailable (), ALLOC_POISON), SEEK_CUR);
                        }
                    }
                    // Otherwise, we fit in the ramainder. Check if what will remain
                    // after our allocation would be too small for a block and cause
                    // the next allocation to straddle the page boundry...
                    else if (THEKOGANS_UTIL_LIKELY (remainder >= size + File::Block::SIZE) &&
                            THEKOGANS_UTIL_UNLIKELY ((remainder - size - File::Block::SIZE) < File::MIN_BLOCK_SIZE)) {
                        // ...it is. Round up the size request to align the next
                        // allocation to a page boundary.
                        size = remainder - File::Block::SIZE;
                    }
                    // No free block large enough is found? Grow the file.
                    offset = GrowFile (file, File::Block::SIZE + size);
                }
                // By now we got our block by either reusing a free one or growing the file.
                File::Block block (file, offset, 0, size);
                block.Write ();
                if (file->IsSecure ()) {
                    File::Range range (file, block.GetOffset (), block.GetSize (), false);
                    range.Seek (
                        util::SecureZeroMemory (range.GetDataPtr (), range.GetDataAvailable (), ALLOC_POISON), SEEK_CUR);
                }
            }
            return offset;
        }

        void BTreeAllocator::Free (File::OffsetType offset) {
            if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Structural Logic Error: Blocks can only be freed during transaction "
                    "in progress and allocation phases (%s).",
                    File::Transaction::phaseName[file->GetTransactionPhase ()]);
            }
            if (THEKOGANS_UTIL_UNLIKELY (offset == File::Header::BLOCK_OFFSET)) {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Catastrophic Heap Invariance Violation: Attempted to deallocate "
                    "the master metadata bootstrap anchor page @" THEKOGANS_UTIL_UI64_FORMAT,
                    offset);
            }
            // To honor the Allocator policy, we ignore NULL pointers.
            if (THEKOGANS_UTIL_LIKELY (offset != 0)) {
                util::LockGuard<util::SpinLock> guard (spinLock);
                File::Block block (file, offset);
                block.Read ();
                if (THEKOGANS_UTIL_LIKELY (!block.IsFree ())) {
                    File::OffsetType clearOffset = block.GetOffset ();
                    File::SizeType clearLength = block.GetSize ();
                    // Consolidate adjacent free blocks.
                    File::Block prev (file);
                    if (THEKOGANS_UTIL_LIKELY (block.Prev (prev)) &&
                            prev.IsFree () &&
                            THEKOGANS_UTIL_LIKELY (!prev.IsAllocatorBlock ())) {
                        Remove ({prev.GetSize (), prev.GetOffset ()});
                        if (file->IsSecure ()) {
                            // Assume prev body is clear.
                            clearOffset -= File::Block::SIZE;
                            clearLength += File::Block::SIZE;
                        }
                        else {
                            // Since block will grow to occupy prev,
                            // it's offset is no longer valid.
                            File::Block oldBlock (file, block.GetOffset ());
                            oldBlock.Clear ();
                        }
                        // Back up to cover the prev.
                        block.SetOffset (block.GetOffset () - File::Block::SIZE - prev.GetSize ());
                        block.SetSize (block.GetSize () + File::Block::SIZE + prev.GetSize ());
                    }
                    File::Block next (file);
                    if (THEKOGANS_UTIL_LIKELY (block.Next (next)) && next.IsFree () &&
                            THEKOGANS_UTIL_LIKELY (!next.IsAllocatorBlock ())) {
                        Remove ({next.GetSize (), next.GetOffset ()});
                        if (file->IsSecure ()) {
                            // Assume next body is clear.
                            clearLength += File::Block::SIZE;
                        }
                        else {
                            // Since block will grow to occupy next,
                            // next offset is no longer valid.
                            File::Block oldNext (file, next.GetOffset ());
                            oldNext.Clear ();
                        }
                        // Expand to swallow the next.
                        block.SetSize (block.GetSize () + File::Block::SIZE + next.GetSize ());
                    }
                    if (file->IsSecure ()) {
                        // If we're the last block and we're about to
                        // be lopped off, back up to cover the header
                        // and extend the range to cover the footer.
                        if (THEKOGANS_UTIL_UNLIKELY (block.IsLast ())) {
                            clearOffset -= File::Block::HEADER_SIZE;
                            clearLength += File::Block::SIZE; // HEADER_SIZE + FOOTER_SIZE
                        }
                        File::Range range (file, clearOffset, clearLength, false);
                        range.Seek (
                            util::SecureZeroMemory (range.GetDataPtr (), range.GetDataAvailable (), FREE_POISON), SEEK_CUR);
                    }
                    // If we're not the last block...
                    if (THEKOGANS_UTIL_LIKELY (!block.IsLast ())) {
                        block.SetFree (true);
                        block.Write ();
                        // ...add it to the free list.
                        Insert ({block.GetSize (), block.GetOffset ()});
                    }
                    else {
                        // If we are, truncate the heap.
                        ShrinkFile (file, File::Block::SIZE + block.GetSize ());
                    }
                }
                else {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Attempting to free an unallocated block @" THEKOGANS_UTIL_UI64_FORMAT,
                        offset);
                }
            }
        }

        File::OffsetType BTreeAllocator::Realloc (
                File::OffsetType offset,
                File::SizeType size,
                bool moveData) {
            if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Structural Logic Error: Blocks can only be reallocated during transaction "
                    "in progress and allocation phases (%s).",
                    File::Transaction::phaseName[file->GetTransactionPhase ()]);
            }
            if (THEKOGANS_UTIL_UNLIKELY (offset == 0)) {
                offset = Alloc (size);
            }
            else if (THEKOGANS_UTIL_LIKELY (size > 0)) {
                if (THEKOGANS_UTIL_UNLIKELY (offset == File::Header::BLOCK_OFFSET)) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Catastrophic Heap Invariance Violation: Attempted to reallocate "
                        "the master metadata bootstrap anchor page @" THEKOGANS_UTIL_UI64_FORMAT,
                        offset);
                }
                File::Block block (file, offset);
                block.Read ();
                if (THEKOGANS_UTIL_UNLIKELY (block.IsFree ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Attempting to reallocate an unallocated block @"
                        THEKOGANS_UTIL_UI64_FORMAT,
                        offset);
                }
                if (THEKOGANS_UTIL_UNLIKELY (size < File::MIN_USER_DATA_SIZE)) {
                    size = File::MIN_USER_DATA_SIZE;
                }
                if (block.GetSize () < size) {
                    // See if there's an ajacent free block we can grow in to.
                    bool grownInPlace = false;
                    {
                        util::LockGuard<util::SpinLock> guard (spinLock);
                        File::Block next (file);
                        if (THEKOGANS_UTIL_UNLIKELY (block.Next (next) &&
                                next.IsFree () && !next.IsAllocatorBlock ())) {
                            File::SizeType available =
                                block.GetSize () + next.GetSize () + File::Block::SIZE;
                            if (available >= size) {
                                Remove ({next.GetSize (), next.GetOffset ()});
                                // See if we need to split up next.
                                if (file->IsSecure ()) {
                                    File::Range range (file,
                                        block.GetOffset () + block.GetSize (), File::Block::SIZE, false);
                                    range.Seek (
                                        util::SecureZeroMemory (
                                            range.GetDataPtr (), range.GetDataAvailable (), REALLOC_POISON), SEEK_CUR);
                                }
                                if (available - size >= File::MIN_BLOCK_SIZE) {
                                    next.SetOffset (block.GetOffset () + size + File::Block::SIZE);
                                    next.SetSize (available - size - File::Block::SIZE);
                                    next.Write ();
                                    Insert ({next.GetSize (), next.GetOffset ()});
                                }
                                else {
                                    size = available;
                                }
                                block.SetSize (size);
                                block.Write ();
                                grownInPlace = true;
                            }
                        }
                    }
                    if (THEKOGANS_UTIL_LIKELY (!grownInPlace)) {
                        // Reallocate the block.
                        offset = Alloc (size);
                        if (THEKOGANS_UTIL_UNLIKELY (moveData)) {
                            File::Range oldRange (
                                file, block.GetOffset (), block.GetSize ());
                            File::Range range (file, offset, size, false);
                            range.Seek (oldRange.Read (range.GetDataPtr (), MIN (block.GetSize (), size)), SEEK_CUR);
                            // Assume that Alloc always gives back clean blocks.
                            // No need to manually clear the rest of range.
                        }
                        Free (block.GetOffset ());
                    }
                }
                else if (THEKOGANS_UTIL_UNLIKELY (block.GetSize () > size)) {
                    // Shrink the block.
                    // If the new size leaves room for another block, split existing block.
                    File::SizeType remainder = block.GetSize () - size;
                    if (remainder >= File::MIN_BLOCK_SIZE) {
                        util::LockGuard<util::SpinLock> guard (spinLock);
                        // If this block happens to be the last physical block on the heap,
                        // do not split it into a ghost free-list chunk—truncate the file tail cleanly instead!
                        if (THEKOGANS_UTIL_UNLIKELY (block.IsLast ())) {
                            block.SetSize (size);
                            block.Write ();
                            if (file->IsSecure ()) {
                                File::Range range (file,
                                    block.GetOffset () + block.GetSize () + File::Block::HEADER_SIZE, remainder, false);
                                range.Seek (
                                    util::SecureZeroMemory (
                                        range.GetDataPtr (), range.GetDataAvailable (), REALLOC_POISON), SEEK_CUR);
                            }
                            ShrinkFile (file, remainder);
                        }
                        else {
                            File::Block next (file);
                            if (block.Next (next) && next.IsFree () && !next.IsAllocatorBlock ()) {
                                Remove ({next.GetSize (), next.GetOffset ()});
                                remainder += next.GetSize () + File::Block::SIZE;
                            }
                            next.SetOffset (offset + size + File::Block::SIZE);
                            next.SetFree (true);
                            next.SetSize (remainder - File::Block::SIZE);
                            next.Write ();
                            Insert ({next.GetSize (), next.GetOffset ()});
                            if (file->IsSecure ()) {
                                File::Range range (file, next.GetOffset (), next.GetSize (), false);
                                range.Seek (
                                    util::SecureZeroMemory (
                                        range.GetDataPtr (), range.GetDataAvailable (), REALLOC_POISON), SEEK_CUR);
                            }
                            block.SetSize (size);
                            block.Write ();
                        }
                    }
                }
            }
            else {
                // Realloc (offset, 0, ...) results in block deletion.
                Free (offset);
                offset = 0;
            }
            return offset;
        }

        std::size_t BTreeAllocator::GetFreeList (
                std::vector<File::Allocator::BlockInfo> &freeList) const {
            util::LockGuard<util::SpinLock> guard (const_cast<util::SpinLock &> (spinLock));
            freeList.clear ();
            Iterator it;
            for (FindFirst (it); THEKOGANS_UTIL_UNLIKELY (!it.IsFinished ()); it.Next ()) {
                const Key &key = it.GetKey ();
                freeList.emplace_back (key.offset, key.size);
            }
            std::unordered_set<File::OffsetType> visitedFreeNodeOffsets;
            File::OffsetType freeNodeOffset = header.freeNodeOffset;
            while (freeNodeOffset != 0) {
                if (THEKOGANS_UTIL_LIKELY (visitedFreeNodeOffsets.insert (freeNodeOffset).second)) {
                    freeList.emplace_back (freeNodeOffset, nodeBlockSize);
                    File::Range range (file, freeNodeOffset, File::OffsetTypeSize);
                    range >> freeNodeOffset;
                }
                else {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Cycle detected in BTreeAllocator::GetFreeList @" THEKOGANS_UTIL_UI64_FORMAT,
                        freeNodeOffset);
                }
            }
            std::sort (freeList.begin (), freeList.end ());
            return freeList.size ();
        }

        File::OffsetType BTreeAllocator::AllocNode () {
            File::OffsetType offset = 0;
            if (header.freeNodeOffset != 0) {
                offset = header.freeNodeOffset;
                File::Block block (file, offset);
                block.Read ();
                if (THEKOGANS_UTIL_LIKELY (block.IsFree () && block.IsAllocatorBlock ())) {
                    File::Range range (file, block.GetOffset (), File::OffsetTypeSize);
                    range >> header.freeNodeOffset;
                    SetDirty ();
                }
                else {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Heap corruption @" THEKOGANS_UTIL_UI64_FORMAT
                        ", expecting a free BTreeAllocatorBTree::Node block.",
                        offset);
                }
            }
            else {
                offset = GrowFile (file, File::Block::SIZE + nodeBlockSize);
            }
            File::Block block (file, offset, File::Block::FLAGS_ALLOCATOR_BLOCK, nodeBlockSize);
            block.Write ();
            if (file->IsSecure ()) {
                File::Range range (file, block.GetOffset (), block.GetSize (), false);
                range.Seek (
                    util::SecureZeroMemory (
                        range.GetDataPtr (), range.GetDataAvailable (), ALLOC_POISON), SEEK_CUR);
            }
            return offset;
        }

        void BTreeAllocator::FreeNode (File::OffsetType offset) {
            if (offset != 0) {
                File::Block block (file, offset);
                block.Read ();
                if (THEKOGANS_UTIL_LIKELY (!block.IsFree () && block.IsAllocatorBlock ())) {
                    block.SetFree (true);
                    block.Write ();
                    File::Range range (file, block.GetOffset (), block.GetSize (), false);
                    range << header.freeNodeOffset;
                    if (file->IsSecure ()) {
                        range.Seek (
                            util::SecureZeroMemory (
                                range.GetDataPtr (), range.GetDataAvailable (), FREE_POISON), SEEK_CUR);
                    }
                    header.freeNodeOffset = offset;
                    SetDirty ();
                }
                else {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Heap corruption @" THEKOGANS_UTIL_UI64_FORMAT
                        ", expecting an allocated BTreeAllocatorBTree::Node block.",
                        offset);
                }
            }
        }

    } // namespace oodb
} // namespace thekogans
