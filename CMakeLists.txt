cmake_minimum_required(VERSION 3.16)
project(mes_monitor LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Sql Charts)
find_package(OpenMP REQUIRED)

add_executable(mes_monitor
    src/main.cpp
    src/db/Database.cpp
    src/ml/ModelStore.cpp
    src/stats/DeviationAnalyzer.cpp
    src/ui/MainWindow.cpp
    src/ui/TrendWidget.cpp
    src/ui/ShiftSummaryPanel.cpp
    src/ui/ModelCompareDialog.cpp
)
target_include_directories(mes_monitor PRIVATE src)
target_link_libraries(mes_monitor PRIVATE
    Qt6::Widgets Qt6::Sql Qt6::Charts OpenMP::OpenMP_CXX)
