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

/// \struct File::Allocator Allocator.h thekogans/oodb/Allocator.h
///
/// \brief
struct _LIB_THEKOGANS_OODB_DECL Allocator : public virtual RefCounted {
    /// \brief
    /// Allocator is a \see{oodb::DynamicCreatable} abstract base.
    THEKOGANS_UTIL_DECLARE_REF_COUNTED_POINTERS (Allocator)

#if defined (THEKOGANS_OODB_CONFIG_Debug)
    static constexpr util::ui8 ALLOC_POISON = 0xCD;
    static constexpr util::ui8 REALLOC_POISON = 0xCE;
    static constexpr util::ui8 FREE_POISON = 0xDD;
#else // defined (THEKOGANS_OODB_CONFIG_Debug)
    static constexpr util::ui8 ALLOC_POISON = 0;
    static constexpr util::ui8 REALLOC_POISON = 0;
    static constexpr util::ui8 FREE_POISON = 0;
#endif // defined (THEKOGANS_OODB_CONFIG_Debug)

    /// \brief
    /// Allocate a block.
    /// \param[in] size Size of block to allocate.
    /// \return Offset to the allocated block.
    virtual OffsetType Alloc (SizeType size) = 0;
    /// \brief
    /// Free a previously Alloc(ated) block.
    /// \param[in] offset Offset of block to free.
    virtual void Free (OffsetType offset) = 0;
    /// \brief
    /// Resize a block. Make it bigger or smaller.
    /// \param[in] offset Offset of \see{Block} to resize.
    /// \param[in] newSize New \see{Block} size.
    /// \param[in] moveData true == Copy the data to the new block.
    /// \return If newSize is greater than current size, return the
    /// new \see{Block} offset. If not, return the old \see{Block}
    /// offset.
    virtual OffsetType Realloc (
        OffsetType offset,
        SizeType newSize,
        bool moveData = true) = 0;

    using BlockInfo = std::pair<OffsetType, SizeType>;
    virtual std::size_t GetFreeList (std::vector<BlockInfo> &freeList) const = 0;

protected:
    inline OffsetType GrowFile (
            File *file,
            SizeType blockSize) noexcept {
        OffsetType offset = file->size + Block::HEADER_SIZE;
        file->size += blockSize;
        return offset;
    }

    inline SizeType ShrinkFile (
            File *file,
            SizeType blockSize) noexcept {
        file->size -= blockSize;
        file->Shrink (file->size);
        return file->size;
    }
};
