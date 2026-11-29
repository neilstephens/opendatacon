# Check the assembled build or install web root: cmake -DWEB_ROOT=... -P this file.
if(NOT DEFINED WEB_ROOT OR NOT IS_DIRECTORY "${WEB_ROOT}")
	message(FATAL_ERROR "WEB_ROOT must point to an assembled WebUI directory")
endif()

file(GLOB _pages "${WEB_ROOT}/*.html")
if(NOT _pages)
	message(FATAL_ERROR "No WebUI pages found in ${WEB_ROOT}")
endif()
foreach(_page IN LISTS _pages)
	file(READ "${_page}" _html)
	string(REGEX MATCHALL "(src|href)[ \t]*=[ \t]*\"/(vendor|common_modules)/[^\"]+\"" _references "${_html}")
	foreach(_reference IN LISTS _references)
		string(REGEX REPLACE "^[^\"]*\"/([^\"]+)\"$" "\\1" _asset "${_reference}")
		if(NOT EXISTS "${WEB_ROOT}/${_asset}")
			message(FATAL_ERROR "${_page} references missing asset ${_asset}")
		endif()
	endforeach()
endforeach()

# These files are loaded indirectly by Ace and DataTables CSS, not by HTML.
foreach(_asset
	vendor/ace/mode-lua.js vendor/ace/theme-cloud9_night.js
	vendor/ace/worker-lua.js vendor/ace/ext-searchbox.js
	vendor/datatables/images/sort_asc.png vendor/datatables/images/sort_asc_disabled.png
	vendor/datatables/images/sort_both.png vendor/datatables/images/sort_desc.png
	vendor/datatables/images/sort_desc_disabled.png
	vendor/licenses/jquery.txt vendor/licenses/bootstrap.txt vendor/licenses/popper.txt
	vendor/licenses/bootstrap-select.txt vendor/licenses/datatables.txt
	vendor/licenses/datatables-style.txt vendor/licenses/bootstrap-treeview.txt
	vendor/licenses/ace.txt)
	if(NOT EXISTS "${WEB_ROOT}/${_asset}")
		message(FATAL_ERROR "Missing WebUI asset ${_asset}")
	endif()
endforeach()
message(STATUS "WebUI assets verified in ${WEB_ROOT}")
