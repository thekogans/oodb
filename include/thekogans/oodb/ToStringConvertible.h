// Copyright 2016 Boris Kogan (boris@thekogans.net)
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

#if !defined (__thekogans_oodb_ToStringConvertible_h)
#define __thekogans_oodb_ToStringConvertible_h

#include <string>
#include "thekogans/util/RefCounted.h"
#include "thekogans/oodb/Config.h"

namespace thekogans {
    namespace oodb {

        struct _LIB_THEKOGANS_OODB_DECL ToStringConvertible : public virtual util::RefCounted {
            THEKOGANS_UTIL_DECLARE_REF_COUNTED_POINTERS (ToStringConvertible)
            virtual std::string ToString () const = 0;
        };

    } // namespace oodb
} // namespace thekogans

#endif // !defined (__thekogans_oodb_ToStringConvertible_h)
