# The sounds of BB3+: the WAV files of this folder, built into the program. The
# build writes bb3-sounds.c with the bytes of each file (sounds.h). sound.cpp
# finds a sound by its file name and plays it with SDL, which reads PCM (8 to
# 32 bit, float), IMA ADPCM and MS ADPCM files, at any rate, mono or stereo.
#
#   include(<repository>/src/bb3/sounds/sounds.cmake)
#   bb3_add_sounds(<target>)

if(CMAKE_SCRIPT_MODE_FILE)
    # cmake -DOUTPUT=<file> -P sounds.cmake, the command of bb3_add_sounds
    file(GLOB wavs "${CMAKE_CURRENT_LIST_DIR}/*.wav")
    list(SORT wavs)
    list(LENGTH wavs count)
    if(count EQUAL 0)
        message(FATAL_ERROR "No WAV files in ${CMAKE_CURRENT_LIST_DIR}")
    endif()
    # 32 bytes a line
    string(REPEAT "0x..," 32 line)
    set(arrays "")
    set(table "")
    foreach(wav IN LISTS wavs)
        get_filename_component(name "${wav}" NAME)
        string(MAKE_C_IDENTIFIER "${name}" id)
        file(READ "${wav}" hex HEX)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
        string(REGEX REPLACE "(${line})" "\\1\n    " bytes "${bytes}")
        string(APPEND arrays "static const unsigned char ${id}[] = {\n    ${bytes}\n};\n\n")
        string(APPEND table "    { \"${name}\", ${id}, sizeof(${id}) },\n")
    endforeach()
    file(WRITE "${OUTPUT}"
        "/* Made by src/bb3/sounds/sounds.cmake from the WAV files of src/bb3/sounds. */\n\n"
        "#include <bb3/sounds/sounds.h>\n\n"
        "${arrays}"
        "const BB3SoundFile bb3_soundFiles[] = {\n${table}};\n\n"
        "const int bb3_numSoundFiles = ${count};\n")
    return()
endif()

function(bb3_add_sounds target)
    set(dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    file(GLOB wavs CONFIGURE_DEPENDS "${dir}/*.wav")
    set(output "${CMAKE_CURRENT_BINARY_DIR}/bb3-sounds.c")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" "-DOUTPUT=${output}" -P "${dir}/sounds.cmake"
        DEPENDS ${wavs} "${dir}/sounds.cmake"
        COMMENT "The sounds of BB3+ (src/bb3/sounds)"
        VERBATIM)
    target_sources(${target} PRIVATE "${output}")
endfunction()
