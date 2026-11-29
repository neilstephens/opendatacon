# Browser dependencies are npm release archives, fetched without requiring npm.
# Update the version, URL and SHA256 together, then test the WebUI pages.
include(FetchContent)

FetchContent_Declare(odc_webui_jquery
	URL https://registry.npmjs.org/jquery/-/jquery-3.5.1.tgz
	URL_HASH SHA256=fd0777746021f1955e1c1fc37abfc1c8fef902ede842640672a594d022f8fe39)
FetchContent_Declare(odc_webui_bootstrap
	URL https://registry.npmjs.org/bootstrap/-/bootstrap-4.5.0.tgz
	URL_HASH SHA256=aea699f43f88e3f741ff2f3a1a1e6666b3bbb8300650cddc51aed69921419a05)
FetchContent_Declare(odc_webui_bootstrap_select
	URL https://registry.npmjs.org/bootstrap-select/-/bootstrap-select-1.13.14.tgz
	URL_HASH SHA256=9b136967a20c98ec64fe6d3ebac63621a3ba06dd87def1598b95a60879cd44a1)
FetchContent_Declare(odc_webui_datatables
	URL https://registry.npmjs.org/datatables.net/-/datatables.net-1.10.20.tgz
	URL_HASH SHA256=ddebe7e2e3933e1488649f4fa4cc54b875e593b0cd0709187b2fe81f0034fa46)
FetchContent_Declare(odc_webui_datatables_style
	URL https://registry.npmjs.org/datatables.net-dt/-/datatables.net-dt-1.10.20.tgz
	URL_HASH SHA256=7a8224c3aec6d04856674bcc170ba76fc508d3ee2d9b7b0ca1c7398c37e3e691)
FetchContent_Declare(odc_webui_treeview
	URL https://registry.npmjs.org/bootstrap-treeview/-/bootstrap-treeview-1.2.0.tgz
	URL_HASH SHA256=c419ef83f269e10563cb5cb8369bd33e59f37a8b322abeb752942087c02b01e6)
FetchContent_Declare(odc_webui_ace
	URL https://registry.npmjs.org/ace-builds/-/ace-builds-1.23.1.tgz
	URL_HASH SHA256=14c900a5c5e2859a3a4f5cdf8297be40316385d9d6ea0809116d046dfc4b32c3)

FetchContent_MakeAvailable(odc_webui_jquery odc_webui_bootstrap
	odc_webui_bootstrap_select odc_webui_datatables odc_webui_datatables_style
	odc_webui_treeview odc_webui_ace)

# Stage only assets used by the UI and their licenses. configure_file tracks
# changes to locally supplied sources and fails if an expected asset is absent.
set(WEBUI_VENDOR_DIR "${CMAKE_CURRENT_BINARY_DIR}/web-vendor")
function(webui_stage source destination)
	get_filename_component(_dir "${WEBUI_VENDOR_DIR}/${destination}" DIRECTORY)
	file(MAKE_DIRECTORY "${_dir}")
	configure_file("${source}" "${WEBUI_VENDOR_DIR}/${destination}" COPYONLY)
endfunction()

webui_stage("${odc_webui_jquery_SOURCE_DIR}/dist/jquery.min.js" "jquery/jquery.min.js")
webui_stage("${odc_webui_jquery_SOURCE_DIR}/LICENSE.txt" "licenses/jquery.txt")
webui_stage("${odc_webui_bootstrap_SOURCE_DIR}/dist/css/bootstrap.min.css" "bootstrap/bootstrap.min.css")
webui_stage("${odc_webui_bootstrap_SOURCE_DIR}/dist/js/bootstrap.bundle.min.js" "bootstrap/bootstrap.bundle.min.js")
webui_stage("${odc_webui_bootstrap_SOURCE_DIR}/LICENSE" "licenses/bootstrap.txt")
# The bundle includes Popper 1.16.0, whose MIT license is in its unminified
# source comment but is stripped from the minified distribution.
set(_bootstrap_bundle "${odc_webui_bootstrap_SOURCE_DIR}/dist/js/bootstrap.bundle.js")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_bootstrap_bundle}")
file(READ "${_bootstrap_bundle}" _bundle_source)
string(FIND "${_bundle_source}" "/**!\n   * @fileOverview Kickass library" _popper_start)
if(_popper_start EQUAL -1)
	message(FATAL_ERROR "Could not locate the bundled Popper license in ${_bootstrap_bundle}")
endif()
string(SUBSTRING "${_bundle_source}" ${_popper_start} -1 _popper_comment)
string(FIND "${_popper_comment}" "*/" _popper_end)
if(_popper_end EQUAL -1)
	message(FATAL_ERROR "Incomplete Popper license in ${_bootstrap_bundle}")
endif()
math(EXPR _popper_length "${_popper_end} + 2")
string(SUBSTRING "${_popper_comment}" 0 ${_popper_length} _popper_license)
file(WRITE "${WEBUI_VENDOR_DIR}/licenses/popper.txt" "${_popper_license}\n")
webui_stage("${odc_webui_bootstrap_select_SOURCE_DIR}/dist/css/bootstrap-select.min.css" "bootstrap-select/bootstrap-select.min.css")
webui_stage("${odc_webui_bootstrap_select_SOURCE_DIR}/dist/js/bootstrap-select.min.js" "bootstrap-select/bootstrap-select.min.js")
webui_stage("${odc_webui_bootstrap_select_SOURCE_DIR}/LICENSE" "licenses/bootstrap-select.txt")
webui_stage("${odc_webui_datatables_SOURCE_DIR}/js/jquery.dataTables.min.js" "datatables/js/jquery.dataTables.min.js")
webui_stage("${odc_webui_datatables_SOURCE_DIR}/License.txt" "licenses/datatables.txt")
webui_stage("${odc_webui_datatables_style_SOURCE_DIR}/css/jquery.dataTables.min.css" "datatables/css/jquery.dataTables.min.css")
webui_stage("${odc_webui_datatables_style_SOURCE_DIR}/License.txt" "licenses/datatables-style.txt")
foreach(_image sort_asc.png sort_asc_disabled.png sort_both.png sort_desc.png sort_desc_disabled.png)
	webui_stage("${odc_webui_datatables_style_SOURCE_DIR}/images/${_image}" "datatables/images/${_image}")
endforeach()
webui_stage("${odc_webui_treeview_SOURCE_DIR}/dist/bootstrap-treeview.min.js" "treeview/bootstrap-treeview.min.js")
webui_stage("${odc_webui_treeview_SOURCE_DIR}/LICENSE" "licenses/bootstrap-treeview.txt")
foreach(_file ace.js mode-lua.js theme-cloud9_night.js worker-lua.js ext-searchbox.js)
	webui_stage("${odc_webui_ace_SOURCE_DIR}/src-min-noconflict/${_file}" "ace/${_file}")
endforeach()
webui_stage("${odc_webui_ace_SOURCE_DIR}/LICENSE" "licenses/ace.txt")
