#pragma once

// Reflection annotations (D-032). They expand to nothing; tools/reflect/ayana_reflect.py
// reads them at build time and writes the reflection tables (see ayana_reflect() in
// cmake/Reflection.cmake).
//
//   AYANA_COMPONENT(attrs...)  before a struct: an ECS component (the Inspector, the
//                              serializer and scripts can add/get/remove it on entities)
//   AYANA_STRUCT(attrs...)     before a struct: a reflected value type (used inside components)
//   AYANA_ENUM(attrs...)       before an enum: names for its values
//   AYANA_FIELD(attrs...)      before a data member: attributes for that member
//   AYANA_IGNORE()             before a data member: don't reflect it
//   AYANA_FUNCTION(attrs...)   before a free function: part of the script API, described in the
//                              reflection manifest (no C++ registration; D-053)
//
// Every public data member of a reflected struct is reflected unless it is ignored.
// Supported member types: bool, integers, float, double, std::string, math::vec2/3/4,
// math::quat, Guid, ecs::Entity, reflected enums and structs, std::vector of those.
//
// Type attributes:  DisplayName = "..", Category = "..", Icon = "..", Tooltip = "..", Hidden,
//                   Transient (a component the scene serializer doesn't write itself)
// Field attributes: DisplayName = "..", Tooltip = "..", Min = n, Max = n, Step = n, Category = "..",
//                   Hidden (not shown in the Inspector), ReadOnly, Transient (not saved),
//                   Color (a vec3/vec4 edited as a color), Multiline (a string edited as text),
//                   Asset = Texture|Model|Material|Audio|Script|Scene|Prefab (a std::string asset path; scene
//                   files store the asset's Guid, D-034)
// Enum attributes:  DisplayName = ".."
// Function attributes: Group = .. (the table or type in scripts), Name = .., Property = .. (an Entity
//                   property; Setter marks the setter), Method = .. (an Entity method), Hidden, Tooltip,
//                   DisplayName, Category; Lua details: Varargs, Alias = .., CustomLua
//
// Doc comments: the comment lines right above a declaration (or above its annotation), else a comment that
// trails it on the same line, go into the manifest as "doc".

#define AYANA_COMPONENT(...)
#define AYANA_STRUCT(...)
#define AYANA_ENUM(...)
#define AYANA_FIELD(...)
#define AYANA_IGNORE()
#define AYANA_FUNCTION(...)
