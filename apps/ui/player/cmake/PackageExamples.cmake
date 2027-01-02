# Copies what the player opens into a folder: the player's own screen and each app its list names
# (examples/player/lisp/apps.lisp), in Lisp, with their pictures, the files they share, and the licences. The checks, the
# notes and the other notation stay out. `index.txt` names every file, after a line that changes when any of them does:
# Android's program unpacks them by it.
#
#   cmake -DROOT=<the repository> -DOUT=<the folder> -P PackageExamples.cmake
cmake_minimum_required(VERSION 3.25)
set(examples ${ROOT}/examples)
file(READ ${examples}/player/lisp/apps.lisp text)
string(REGEX MATCHALL "{:id [a-z0-9-]+" apps "${text}") # each entry starts with its app's id
if(NOT apps)
	message(FATAL_ERROR "examples/player/lisp/apps.lisp lists no app")
endif()
set(folders player/lisp player/assets shared/addons shared/components shared/fonts shared/languages)
foreach(entry IN LISTS apps)
	string(REPLACE "{:id " "" app "${entry}")
	if(NOT EXISTS ${examples}/${app}/lisp/app.lisp)
		message(FATAL_ERROR "examples/player/lisp/apps.lisp names ${app}, which has no examples/${app}/lisp/app.lisp")
	endif()
	list(APPEND folders ${app}/lisp ${app}/assets)
endforeach()

set(files)
set(stamp)
foreach(folder ${folders})
	file(GLOB_RECURSE found RELATIVE ${examples} ${examples}/${folder}/*)
	list(FILTER found EXCLUDE REGEX "(^|/)\\.|\\.scenarios\\.json$|\\.scenario\\.lisp$|\\.policy\\.(json|lisp)$|\\.(md|py)$")
	list(APPEND files ${found})
endforeach()
list(SORT files)
foreach(file ${files})
	file(SHA256 ${examples}/${file} hash)
	string(APPEND stamp "${file} ${hash}\n")
	file(COPY_FILE ${examples}/${file} ${OUT}/${file}.new RESULT failed) # the folder may not be there yet
	if(failed)
		get_filename_component(parent ${OUT}/${file} DIRECTORY)
		file(MAKE_DIRECTORY ${parent})
		file(COPY_FILE ${examples}/${file} ${OUT}/${file}.new)
	endif()
	file(RENAME ${OUT}/${file}.new ${OUT}/${file})
endforeach()
foreach(file LICENSE NOTICE THIRD_PARTY_NOTICES.md)
	file(MAKE_DIRECTORY ${OUT}/licences)
	file(COPY_FILE ${ROOT}/${file} ${OUT}/licences/${file} ONLY_IF_DIFFERENT)
	file(SHA256 ${ROOT}/${file} hash)
	string(APPEND stamp "${file} ${hash}\n")
	list(APPEND files licences/${file})
endforeach()

# What an earlier build put there and isn't wanted any more
file(GLOB_RECURSE there RELATIVE ${OUT} ${OUT}/*)
list(REMOVE_ITEM there ${files} index.txt)
foreach(file ${there})
	file(REMOVE ${OUT}/${file})
endforeach()
string(SHA256 stamp "${stamp}")
list(JOIN files "\n" names)
file(WRITE ${OUT}/index.txt "${stamp}\n${names}\n")
