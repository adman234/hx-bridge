# cmake -DIN=index_html.h -DOUT=index_html_win.h -P embed_page.cmake
#
# index_html.h holds the page as raw string literals R"HTML( ... )HTML" with comments between them.
# This joins the literals' contents and writes them as a byte array (MSVC refuses string literals
# over 16 KB, and the page is about 64 KB). Works on the hex form of the file, so no character in
# the page can upset CMake's string handling.
file(READ "${IN}" hex HEX)
set(open_hex "522248544d4c28")   # R"HTML(
set(close_hex "2948544d4c22")    # )HTML"
set(page "")
set(rest "${hex}")
while(TRUE)
  # find the next opening marker at a byte boundary (an even hex offset)
  set(skip 0)
  while(TRUE)
    string(SUBSTRING "${rest}" ${skip} -1 probe)
    string(FIND "${probe}" "${open_hex}" at)
    if(at EQUAL -1)
      break()
    endif()
    math(EXPR at "${at} + ${skip}")
    math(EXPR odd "${at} % 2")
    if(odd EQUAL 0)
      break()
    endif()
    math(EXPR skip "${at} + 1")
  endwhile()
  if(at EQUAL -1)
    break()
  endif()
  string(LENGTH "${open_hex}" n)
  math(EXPR start "${at} + ${n}")
  string(SUBSTRING "${rest}" ${start} -1 rest)
  set(skip 0)
  while(TRUE)
    string(SUBSTRING "${rest}" ${skip} -1 probe)
    string(FIND "${probe}" "${close_hex}" end)
    if(end EQUAL -1)
      message(FATAL_ERROR "${IN}: an R\"HTML( literal is not closed")
    endif()
    math(EXPR end "${end} + ${skip}")
    math(EXPR odd "${end} % 2")
    if(odd EQUAL 0)
      break()
    endif()
    math(EXPR skip "${end} + 1")
  endwhile()
  string(SUBSTRING "${rest}" 0 ${end} piece)
  string(APPEND page "${piece}")
  string(LENGTH "${close_hex}" n)
  math(EXPR next "${end} + ${n}")
  string(SUBSTRING "${rest}" ${next} -1 rest)
endwhile()
string(LENGTH "${page}" hexlen)
if(hexlen EQUAL 0)
  message(FATAL_ERROR "${IN}: no R\"HTML( literals found")
endif()
math(EXPR bytes "${hexlen} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," arr "${page}")
string(REGEX REPLACE "((0x[0-9a-f][0-9a-f],){24})" "\\1\n" arr "${arr}")
file(WRITE "${OUT}.tmp"
"// Made by windows/embed_page.cmake from firmware/bridge/src/index_html.h (${bytes} bytes). Don't edit.
#pragma once
static const unsigned char INDEX_HTML_BYTES[] = {
${arr}0x00};
static const char *const INDEX_HTML = (const char *)INDEX_HTML_BYTES;
")
file(RENAME "${OUT}.tmp" "${OUT}")
