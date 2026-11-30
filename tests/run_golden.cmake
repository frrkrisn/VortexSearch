# Replays golden/session.txt and compares the output with golden/expected.txt.
# Timing values are removed first. Run with -DUPDATE=ON to regenerate the expected file.
execute_process(
  COMMAND ${VORTEX} data/corpus
  WORKING_DIRECTORY ${ROOT}
  INPUT_FILE ${ROOT}/tests/golden/session.txt
  OUTPUT_VARIABLE actual
  RESULT_VARIABLE status)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "vortex exited with ${status}")
endif()

string(REPLACE "\r" "" actual "${actual}")
string(REGEX REPLACE "\\([0-9]+ us\\)" "(T us)" actual "${actual}")
string(REGEX REPLACE "in [0-9]+ ms" "in T ms" actual "${actual}")

if(UPDATE)
  file(WRITE ${ROOT}/tests/golden/expected.txt "${actual}")
else()
  file(READ ${ROOT}/tests/golden/expected.txt expected)
  string(REPLACE "\r" "" expected "${expected}")
  if(NOT actual STREQUAL expected)
    file(WRITE ${OUT}/golden_actual.txt "${actual}")
    message(FATAL_ERROR "Output differs. See ${OUT}/golden_actual.txt")
  endif()
endif()
