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

#if !defined (__thekogans_oodb_BTreeKeys_h)
#define __thekogans_oodb_BTreeKeys_h

#include <string>
#include "thekogans/util/SlabAllocator.h"
#include "thekogans/util/Types.h"
#include "thekogans/util/GUID.h"
#include "thekogans/util/Serializable.h"
#include "thekogans/util/Serializer.h"
#include "thekogans/util/StringUtils.h"
#include "thekogans/oodb/Config.h"
#include "thekogans/oodb/BTree.h"

namespace thekogans {
    namespace oodb {

        /// \struct StringKey BTreeKeys.h thekogans/oodb/BTreeKeys.h
        ///
        /// \brief
        /// Variable size string key.
        struct _LIB_THEKOGANS_OODB_DECL StringKey : public BTree::Key {
            /// \brief
            /// StringKey is a \see{Serializable}.
            THEKOGANS_UTIL_DECLARE_SERIALIZABLE (StringKey)
            /// \brief
            /// StringKey has a private heap to help with memory fragmentation.
            THEKOGANS_UTIL_IMPLEMENT_GLOBAL_SLAB_ALLOCATOR_FUNCTIONS (
                StringKey,
                util::Policy::SlotsPerPage<1024>,
                util::Policy::TLCSize<256>)

            /// \brief
            /// The actual key.
            std::string key;
            /// \brief
            /// Used in searches. Not stored in \see{BTree}.
            bool ignoreCase;

            /// \brief
            /// ctor.
            /// \param[in] key_ std::string to initialize this key with.
            /// \param[in] ignoreCase_ Used in searches.
            StringKey (
                const std::string &key_ = std::string (),
                bool ignoreCase_ = false) :
                key (key_),
                ignoreCase (ignoreCase_) {}

            // BTree::Key
            /// \brief
            /// Used to find keys with matching prefixs.
            /// \param[in] key_ Key to compare against.
            /// \return -1 == this is < key_, 0 == this == prefix of key_,
            /// 1 == this is greater than key_.
            virtual util::i32 PrefixCompare (const Key &key_) const override;
            /// \brief
            /// Used to order keys.
            /// \param[in] key_ Key to compare against.
            /// \return -1 == this is < key_, 0 == this == key_, 1 == this is greater than key_.
            virtual util::i32 Compare (const Key &key_) const override;

            // Serializable
            /// \brief
            /// Return the serialized key size.
            /// \return Serialized key size.
            virtual std::size_t Size (util::Serializer &serializer) noexcept override {
                return util::Serializer::Size (key);
            }

            /// \brief
            /// Read the key from the given serializer.
            /// \param[in] header \see{Serializable::Header}.
            /// \param[in] serializer \see{Serializer} to read the key from.
            virtual void Read (util::Serializer &serializer) override {
                serializer >> key;
            }
            /// \brief
            /// Write the key to the given serializer.
            /// \param[out] serializer \see{Serializer} to write the key to.
            virtual void Write (util::Serializer &serializer) override {
                serializer << key;
            }

            // Cloneable
            virtual Cloneable::SharedPtr Clone () const override {
                return new StringKey (key, ignoreCase);
            }

            // ToStringConvertible
            virtual std::string ToString () const override {
                return key;
            }
        };

        /// \struct GUIDKey BTreeKeys.h thekogans/oodb/BTreeKeys.h
        ///
        /// \brief
        /// GUID key.
        struct _LIB_THEKOGANS_OODB_DECL GUIDKey : public BTree::Key {
            /// \brief
            /// GUIDKey is a \see{Serializable}.
            THEKOGANS_UTIL_DECLARE_SERIALIZABLE (GUIDKey)
            /// \brief
            /// GUIDKey has a private heap to help with memory fragmentation.
            THEKOGANS_UTIL_IMPLEMENT_GLOBAL_SLAB_ALLOCATOR_FUNCTIONS (GUIDKey)

            /// \brief
            /// The actual key.
            util::GUID key;
            /// \brief
            /// Used to specify prefixes in searches.
            std::size_t length;
            /// \brief
            /// Used for comparisons.
            std::string hexString;

            /// \brief
            /// ctor.
            /// \param[in] key_ \see{GUID} to initialize this key with.
            /// \param[in] length_ Used to specify prefixes in searches.
            GUIDKey (
                const util::GUID &key_ = util::GUID {},
                std::size_t length_ = util::GUID::SIZE) :
                key (key_),
                length (length_),
                hexString (util::HexEncodeBuffer (key.data, length, false)) {}

            // BTree::Key
            /// \brief
            /// Used to find keys with matching prefixs.
            /// \param[in] key_ Key to compare against.
            /// \return -1 == this is < key_, 0 == this == prefix of key_,
            /// 1 == this is greater than key_.
            virtual util::i32 PrefixCompare (const Key &key_) const override;
            /// \brief
            /// Used to order keys.
            /// \param[in] key_ Key to compare against.
            /// \return -1 == this is < key_, 0 == this == key_, 1 == this is greater than key_.
            virtual util::i32 Compare (const Key &key_) const override;

            // Serializable
            /// \brief
            /// Read the key from the given serializer.
            /// \param[in] serializer \see{Serializer} to read the key from.
            virtual void Read (util::Serializer &serializer) override {
                serializer >> key;
                length = util::GUID::SIZE;
                hexString = util::HexEncodeBuffer (key.data, length, false);
            }
            /// \brief
            /// Write the key to the given serializer.
            /// \param[out] serializer \see{Serializer} to write the key to.
            virtual void Write (util::Serializer &serializer) override {
                serializer << key;
            }

            // Cloneable
            virtual Cloneable::SharedPtr Clone () const override {
                return new GUIDKey (key, length);
            }

            // ToStringConvertible
            virtual std::string ToString () const override {
                return hexString;
            }
        };

    } // namespace oodb
} // namespace thekogans

#endif // !defined (__thekogans_oodb_BTreeKeys_h)
