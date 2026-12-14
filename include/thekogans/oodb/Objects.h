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

#if !defined (__thekogans_oodb_Objects_h)
#define __thekogans_oodb_Objects_h

#include <string>
#include <vector>
#include "thekogans/util/GUID.h"
#include "thekogans/util/SerializableValues.h"
#include "thekogans/oodb/Config.h"
#include "thekogans/oodb/File.h"

namespace thekogans {
    namespace oodb {

        /// \struct StringObject Objects.h thekogans/oodb/Objects.h
        ///
        /// \brief
        /// Variable size string object.
        struct _LIB_THEKOGANS_OODB_DECL StringObject :
                public File::Object,
                public util::StringValue {
            /// \brief
            /// StringObject is a \see{File::Object}.
            THEKOGANS_OODB_DECLARE_FILE_OBJECT (StringObject)
            /// \brief
            /// StringObject has a private heap to help with memory fragmentation.
            THEKOGANS_UTIL_IMPLEMENT_GLOBAL_SLAB_ALLOCATOR_FUNCTIONS (StringObject)

            /// \brief
            /// ctor.
            /// \param[in] value std::string to initialize this value with.
            StringObject (
                const std::string &value = std::string ()) :
                StringValue (value) {}

            void SetValue (const std::string &value_) {
                value = value_;
                SetDirty ();
            }
        };

        /// \struct ArrayObject Objects.h thekogans/oodb/Objects.h
        ///
        /// \brief
        /// ArrayObject is a template for storing arrays of types.
        template<typename T>
        struct ArrayObject :
                public File::Object,
                public util::ArrayValue<T> {
            /// \brief
            /// StringArrayObject is a \see{File::Object}.
            THEKOGANS_OODB_DECLARE_FILE_OBJECT (ArrayObject<T>)
            /// \brief
            /// StringObject has a private heap to help with memory fragmentation.
            THEKOGANS_UTIL_IMPLEMENT_GLOBAL_SLAB_ALLOCATOR_FUNCTIONS (ArrayObject<T>)

            /// \brief
            /// ctor.
            /// \param[in] value_ Value to initialize with.
            ArrayObject (
                const std::vector<T> &value = std::vector<T> {}) :
                util::ArrayValue<T> (value) {}

            void AddValue (const T &value_) {
                this->value.push_back (value_);
                SetDirty ();
            }
        };

        using StringArrayObject = ArrayObject<std::string>;
        using AddressArrayObject = ArrayObject<File::Object::Address>;
        using GUIDArrayObject = ArrayObject<util::GUID>;

    } // namespace oodb
} // namespace thekogans

#endif // !defined (__thekogans_oodb_Objects_h)
