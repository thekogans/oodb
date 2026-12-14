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

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
#include <unordered_set>
#include "thekogans/util/Exception.h"
#include "thekogans/util/StringUtils.h"
#include "thekogans/oodb/File.h"

namespace thekogans {
    namespace oodb {

        namespace {
            bool has_non_fill_byte (
                    const std::uint8_t *begin,
                    const std::uint8_t *end,
                    util::ui8 fill = 0) noexcept {
                const auto *p = begin;
                // Fast path for tiny blocks (e.g., 32 bytes)
                if (end - p < 64) {
                    while (p < end) {
                        if (*p != fill) {
                            return true;
                        }
                        ++p;
                    }
                    return false;
                }
                // 1. Align to 8-byte boundary
                while ((reinterpret_cast<std::uintptr_t> (p) & 7u) != 0) {
                    if (*p != fill) {
                        return true;
                    }
                    ++p;
                }
                // Broadcast fill byte across all 8 lanes of a 64-bit word
                const util::ui64 pattern = 0x0101010101010101ULL * fill;
                // 2. Unrolled 32-byte (4 x uint64_t) scan
                while (end - p >= 32) {
                    util::ui64 w0, w1, w2, w3;
                    std::memcpy (&w0, p, 8);
                    std::memcpy (&w1, p + 8, 8);
                    std::memcpy (&w2, p + 16, 8);
                    std::memcpy (&w3, p + 24, 8);

                    if (((w0 ^ pattern) | (w1 ^ pattern) | (w2 ^ pattern) | (w3 ^ pattern)) != 0) {
                        return true;
                    }
                    p += 32;
                }
                // 3. Remaining 8-byte words
                while (end - p >= 8) {
                    util::ui64 w;
                    std::memcpy (&w, p, 8);
                    if ((w ^ pattern) != 0) {
                        return true;
                    }
                    p += 8;
                }
                // 4. Final 0..7 tail bytes
                while (p < end) {
                    if (*p != fill) {
                        return true;
                    }
                    ++p;
                }
                return false;
            }

            bool has_non_zero (
                    const util::ui8 *begin,
                    const util::ui8 *end) noexcept {
                const auto *p = begin;
                // Fast path for tiny blocks (e.g., 32 bytes)
                if (end - p < 64) {
                    while (p < end) {
                        if (*p != 0) {
                            return true;
                        }
                        ++p;
                    }
                    return false;
                }
                // 1. Align to UI64_SIZE-byte boundary
                while ((reinterpret_cast<std::uintptr_t> (p) & 7u) != 0) {
                    if (*p != 0) {
                        return true;
                    }
                    ++p;
                }
                // 2. Unrolled 32-byte (4 x ui64) scan
                while (end - p >= 32) {
                    util::ui64 w0, w1, w2, w3;
                    std::memcpy (&w0, p, util::UI64_SIZE);
                    std::memcpy (&w1, p + util::UI64_SIZE, util::UI64_SIZE);
                    std::memcpy (&w2, p + 16, util::UI64_SIZE);
                    std::memcpy (&w3, p + 24, util::UI64_SIZE);
                    if ((w0 | w1 | w2 | w3) != 0) {
                        return true;
                    }
                    p += 32;
                }
                // 3. Remaining UI64_SIZE-byte words
                while (end - p >= util::UI64_SIZE) {
                    util::ui64 w;
                    std::memcpy (&w, p, util::UI64_SIZE);
                    if (w != 0) {
                        return true;
                    }
                    p += util::UI64_SIZE;
                }
                // 4. Final 0..7 tail bytes
                while (p < end) {
                    if (*p != 0) {
                        return true;
                    }
                    ++p;
                }
                return false;
            }
        }

        void File::HeapWalker::ValidateHeap (
                File *file,
                Callback callback) {
            Block block (file, Header::BLOCK_OFFSET);
            // Check block is intact.
            block.Read ();
            // Block 0 cannot be free.
            if (block.IsFree ()) {
                if (!callback (block, {}, ERROR_FREE_BLOCK_0)) {
                    return;
                }
            }
            std::vector<Block> freeBlockList;
            while (!block.IsLast ()) {
                Block next (file);
                block.Next (next);
                // Two consecutive free blocks.
                if (block.IsFree () && !block.IsAllocatorBlock () &&
                        next.IsFree () && !next.IsAllocatorBlock ()) {
                    if (!callback (block, {}, ERROR_TWO_CONSECUTIVE_FREE_BLOCKS)) {
                        return;
                    }
                }
                if (next.IsFree ()) {
                    if (file->IsSecure ()) {
                        OffsetType nextOffset = next.GetOffset ();
                        SizeType nextSize = next.GetSize ();
                        if (next.IsAllocatorBlock ()) {
                            nextOffset += OffsetTypeSize;
                            nextSize -= OffsetTypeSize;
                        }
                        Range range (file, nextOffset, nextSize);
                        // Garbage in the payload of a secure heap.
                        if (has_non_fill_byte (range.GetDataPtr (),
                                range.GetDataPtr () + range.GetDataAvailable (),
                                Allocator::FREE_POISON) &&
                                !callback (next, {}, ERROR_GARBAGE_IN_PAYLOAD)) {
                            return;
                        }
                    }
                    freeBlockList.push_back (next);
                }
                // Check heap contiguity.
                block = next;
            }
            // Last block is free.
            if (block.IsFree () && !block.IsAllocatorBlock ()) {
                if (!callback (block, {}, ERROR_FREE_LAST_BLOCK)) {
                    return;
                }
            }
            // Check that every free block is accounted for in the allocator btree.
            // Collect all {size, offset} pairs from the allocator's free-list B-tree.
            std::vector<Allocator::BlockInfo> allocatorFreeList;
            file->GetAllocator ()->GetFreeList (allocatorFreeList);
            // 1. Verify exact count match (no leaked free blocks, no phantom B-tree entries).
            if (freeBlockList.size () != allocatorFreeList.size ()) {
                // Report count mismatch
                if (!callback (Block (file), {}, ERROR_FREE_COUNT_MISMATCH)) {
                    return;
                }
            }
            // 2. Verify every physical free block exists in btreeFreeList with exact {size, offset}.
            for (const Block &freeBlock : freeBlockList) {
                std::pair<OffsetType, SizeType> expected{freeBlock.GetOffset (), freeBlock.GetSize ()};
                if (!std::binary_search (allocatorFreeList.begin (), allocatorFreeList.end (), expected)) {
                    if (!callback (freeBlock, {}, ERROR_BLOCK_MISSING_FROM_FREE_LIST)) {
                        return;
                    }
                }
            }
        }

        void File::HeapWalker::CheckForOrphans (
                File *file,
                Callback callback) {
            std::unordered_set<Block> allocatedBlockSet;
            Block block (file, Header::BLOCK_OFFSET);
            block.Read ();
            if (block.IsFree ()) {
                if (!callback (block, {}, ERROR_FREE_BLOCK_0)) {
                    return;
                }
            }
            else {
                allocatedBlockSet.insert (block);
            }
            while (!block.IsLast ()) {
                Block next (file);
                block.Next (next);
                if (!next.IsFree ()) {
                    allocatedBlockSet.insert (next);
                }
                block = next;
            }
            Object::BlockMap allocatorBlockMap;
            Object::BlockMap referencedBlockMap;
            file->GetBlockMap (allocatorBlockMap, referencedBlockMap);
            // 1. Validate all non-owning references BEFORE draining allocatorBlockMap.
            for (const auto &[refBlock, refInfo] : referencedBlockMap) {
                auto physIt = allocatedBlockSet.find (refBlock);
                if (physIt == allocatedBlockSet.end ()) {
                    // Points to a freed/coalesced block.
                    if (!callback (refBlock, refInfo, ERROR_DANGLING_WEAK_REFERENCE)) {
                        return;
                    }
                }
                else if (allocatorBlockMap.find (refBlock) == allocatorBlockMap.end ()) {
                    // Physically allocated, but has no live owner (points to an orphan!).
                    if (!callback (refBlock, refInfo, ERROR_ORPHAN_WEAK_REFERENCE)) {
                        return;
                    }
                }
                else if (physIt->GetSize () < refInfo.header.size) {
                    if (!callback (*physIt, refInfo, ERROR_TRUNCATED_BLOCK)) {
                        return;
                    }
                }
            }
            // 2. Validate physically allocated blocks against the single-owner tree.
            for (const Block &allocatedBlock : allocatedBlockSet) {
                auto it = allocatorBlockMap.find (allocatedBlock);
                if (it == allocatorBlockMap.end ()) {
                    ObjectRange range (file, allocatedBlock.GetOffset (), true);
                    if (!callback (allocatedBlock, {range.context, 0}, ERROR_ORPHAN_BLOCK)) {
                        return;
                    }
                }
                else {
                    if (it->second.count > 1) {
                        if (!callback (allocatedBlock, it->second, ERROR_DUPLICATE_BLOCK_REFERENCE)) {
                            return;
                        }
                    }
                    if (allocatedBlock.GetSize () < it->second.header.size) {
                        if (!callback (allocatedBlock, it->second, ERROR_TRUNCATED_BLOCK)) {
                            return;
                        }
                    }
                    allocatorBlockMap.erase (it);
                }
            }
            // 3. Report any claimed owned blocks that don't exist in allocatedBlockSet.
            for (const auto &[block, info] : allocatorBlockMap) {
                if (info.count > 1) {
                    if (!callback (block, info, ERROR_DUPLICATE_BLOCK_REFERENCE)) {
                        return;
                    }
                }
                if (!callback (block, info, ERROR_DANGLING_BLOCK_REFERENCE)) {
                    return;
                }
            }
        }

        void File::HeapWalker::GetStats (
                File *file,
                Stats &stats) {
            stats.Clear ();
            Block block (file, Header::BLOCK_OFFSET);
            // Check block is intact.
            block.Read ();
            // Block 0 cannot be free.
            if (!block.IsFree ()) {
                stats.arenaSize = file->GetSizeEx ();
                stats.totalBlocks = 1;
                stats.allocatedBlocks = 1;
                SizeType blockSize = block.GetSize ();
                stats.allocatedPayloadBytes = blockSize;
                stats.allocatedBlockBytes = blockSize + Block::SIZE;
            }
            else {
                // FIXME: throw something
                assert (0);
            }
            while (!block.IsLast ()) {
                Block next (file);
                block.Next (next);
                SizeType nextSize = next.GetSize ();
                ++stats.totalBlocks;
                if (next.IsStraddlingPage ()) {
                    ++stats.pageStraddlingBlocks;
                    stats.pageStraddlingPayloadBytes += nextSize;
                    stats.pageStraddlingBlockBytes += nextSize + Block::SIZE;
                }
                if (!next.IsFree ()) {
                    ++stats.allocatedBlocks;
                    stats.allocatedPayloadBytes += nextSize;
                    stats.allocatedBlockBytes += nextSize + Block::SIZE;
                }
                else  {
                    ++stats.freeBlocks;
                    stats.freePayloadBytes += nextSize;
                    stats.freeBlockBytes += nextSize + Block::SIZE;
                    if (stats.largestFreePayload < nextSize) {
                        stats.largestFreePayload = nextSize;
                    }
                    if (stats.smallestFreePayload > nextSize) {
                        stats.smallestFreePayload = nextSize;
                    }
                    std::size_t blockIndex =
                        nextSize <= 64 ? 0 :
                        nextSize <= 256 ? 1 :
                        nextSize <= 1024 ? 2 :
                        nextSize <= 4096 ? 3 :
                        nextSize <= 16384 ? 4 : 5;
                    ++stats.freeSizeHistogram[blockIndex].first;
                    stats.freeSizeHistogram[blockIndex].second += nextSize;
                }
                block = next;
            }
            if (stats.freeBlocks == 0) {
                stats.smallestFreePayload = 0;
            }
        }

    } // namespace oodb
} // namespace thekogans
