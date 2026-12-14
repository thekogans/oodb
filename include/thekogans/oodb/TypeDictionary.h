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

#if !defined (__thekogans_oodb_TypeDictionary_h)
#define __thekogans_oodb_TypeDictionary_h

#include <string>
#include <vector>
#include "thekogans/util/SpinLock.h"
#include "thekogans/util/DynamicCreatable.h"
#include "thekogans/oodb/Config.h"
#include "thekogans/oodb/File.h"

namespace thekogans {
    namespace oodb {

        /// \struct TypeDictionary TypeDictionary.h thekogans/oodb/TypeDictionary.h
        ///
        /// \brief
        /// TypeDictionary
        struct _LIB_THEKOGANS_OODB_DECL TypeDictionary :
                public util::DynamicCreatable::DefaultTypeDictionary,
                public File::Object {
            /// \brief
            /// Declare \see{RefCounted} pointers.
            THEKOGANS_OODB_DECLARE_FILE_OBJECT (TypeDictionary)

        private:
            /// \brief
            /// Synchronization lock.
            util::SpinLock spinLock;

        public:
            virtual IdType GetOrCreateTypeId (const util::HashedString &type) override;
            virtual const util::HashedString &ResolveTypeId (IdType id) override;

        protected:
            // Serializable
            virtual std::size_t Size (util::Serializer &serializer) noexcept override;
            /// \brief
            /// Read the types dictionary from the serializer.
            /// \param[in] serializer \see{Serializer} to read the types from.
            virtual void Read (util::Serializer &serializer) override;
            /// \brief
            /// Write the types dictionary to the serializer.
            /// \param[in] serializer \see{Serializer} to write the types to.
            virtual void Write (util::Serializer &serializer) override;
        };

    } // namespace oodb
} // namespace thekogans

#endif // !defined (__thekogans_oodb_TypeDictionary_h)
