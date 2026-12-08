add_library(drugie_core STATIC
  src/Id.cpp
  src/ObjectKind.cpp
  src/NestingRules.cpp
  src/Document.cpp
  src/Links.cpp
  src/Json.cpp
  src/Serialization.cpp
  src/Time.cpp
  src/Views.cpp
)
target_include_directories(drugie_core PUBLIC include)
