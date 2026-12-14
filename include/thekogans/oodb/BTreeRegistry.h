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

#if !defined (__thekogans_oodb_BTreeRegistry_h)
#define __thekogans_oodb_BTreeRegistry_h

#include <string>
#include "thekogans/oodb/Config.h"
#include "thekogans/oodb/BTree.h"
#include "thekogans/oodb/BTreeKeys.h"
#include "thekogans/oodb/File.h"

namespace thekogans {
    namespace oodb {

        /// \struct BTreeRegistry BTreeRegistry.h
        /// thekogans/oodb/BTreeRegistry.h
        ///
        /// \brief
        /// BTreeRegistry is a \see{File::Registry}.
        /// It uses a \see{BTree} to provide global ordered,
        /// associative storage for \see{File} clients. Use it to
        /// store and retrieve practically any value derived from \see{Serializable}.
        /// The key type is std::string. BTreeRegistry is thread safe.
        struct _LIB_THEKOGANS_OODB_DECL BTreeRegistry :
                public File::Registry,
                public BTree {
            /// \brief
            /// Declare \see{RefCounted} pointers.
            THEKOGANS_OODB_DECLARE_FILE_OBJECT (BTreeRegistry)

            /// \brief
            /// Default number of entries per \see{BTree::Node}.
            static const std::size_t DEFAULT_ENTRIES_PER_NODE = 32;

            /// \brief
            /// ctor.
            /// \param[in] valueIsObject true == \see{BTree::Node} stores values as \see{File::Object}.
            /// \param[in] entriesPerNode Number of entries per \see{BTree::Node}.
            BTreeRegistry (
                bool valueIsObject = true,
                std::size_t entriesPerNode = DEFAULT_ENTRIES_PER_NODE) :
                BTree (
                    StringKey::GetContext (),
                    util::SerializableHeader (),
                    valueIsObject,
                    entriesPerNode) {}

            /// \brief
            /// Given a key, retrieve the associated value. If key is not found, return nullptr.
            /// \param[in] key Key whose value to retrieve.
            /// \return Value @ key, nullptr if key is not found.
            virtual Serializable::SharedPtr GetValue (const std::string &key) override;
            /// \brief
            /// Insert the given key/value pair in to the rgistry.
            /// \param[in] key Key to insert.
            /// \param[in] value Value to insert.
            /// \return true == key/value was inserted. false == duplicate key.
            virtual bool InsertValue (
                const std::string &key,
                Serializable::SharedPtr value) override;
            virtual void RemoveValue (const std::string &key) override;

            /// \brief
            /// BTreeRegistry is neither copy constructable, nor assignable.
            THEKOGANS_UTIL_DISALLOW_COPY_MOVE_AND_ASSIGN (BTreeRegistry)
        };

    } // namespace oodb
} // namespace thekogans

#endif // !defined (__thekogans_oodb_BTreeRegistry_h)
