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

#include "thekogans/oodb/Objects.h"

namespace thekogans {
    namespace oodb {

        THEKOGANS_OODB_IMPLEMENT_FILE_OBJECT (thekogans::oodb::StringObject, 1, 0)
        THEKOGANS_OODB_IMPLEMENT_FILE_OBJECT_T (thekogans::oodb::StringArrayObject, 1, 0)
        THEKOGANS_OODB_IMPLEMENT_FILE_OBJECT_T (thekogans::oodb::AddressArrayObject, 1, 0)
        THEKOGANS_OODB_IMPLEMENT_FILE_OBJECT_T (thekogans::oodb::GUIDArrayObject, 1, 0)

    } // namespace oodb
} // namespace thekogans
