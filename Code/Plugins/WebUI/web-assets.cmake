# Browser dependencies are npm release archives, fetched without requiring npm.
# Update each version and SHA256 together, then test the WebUI pages.
include(FetchContent)

FetchContent_Declare(odc_webui_jquery
	URL https://registry.npmjs.org/jquery/-/jquery-4.1.0.tgz
	URL_HASH SHA256=1cf3fd7020a7ba620a7cf7b7123312374ee1c169eb41a29d67ea4c9f9c15c187)
FetchContent_Declare(odc_webui_bootstrap
	URL https://registry.npmjs.org/bootstrap/-/bootstrap-5.3.9.tgz
	URL_HASH SHA256=06bdf78289c3c12ea99d40df84eedf6278c724c73eebf38f11f3a65b44ec8c94)
FetchContent_Declare(odc_webui_popper
	URL https://registry.npmjs.org/@popperjs/core/-/core-2.11.8.tgz
	URL_HASH SHA256=8e09bdfa912035668e62cea61321bce27cbd011b85672055db25d271bd63af49)
FetchContent_Declare(odc_webui_datatables
	URL https://registry.npmjs.org/datatables.net/-/datatables.net-3.1.6.tgz
	URL_HASH SHA256=101bf0337142f065b0006c716b31903551a246d2d76b4c7ccff72ef57ee0e6f2)
FetchContent_Declare(odc_webui_datatables_style
	URL https://registry.npmjs.org/datatables.net-dt/-/datatables.net-dt-3.1.6.tgz
	URL_HASH SHA256=420d1a1290a9a90d96e9fac99cecefe1b7b34d76ece8c398a3d7492d2206baec)
FetchContent_Declare(odc_webui_treeview
	URL https://registry.npmjs.org/bootstrap-treeview/-/bootstrap-treeview-1.2.0.tgz
	URL_HASH SHA256=c419ef83f269e10563cb5cb8369bd33e59f37a8b322abeb752942087c02b01e6)
FetchContent_Declare(odc_webui_ace
	URL https://registry.npmjs.org/ace-builds/-/ace-builds-1.45.2.tgz
	URL_HASH SHA256=5260354a14533fa8e94572597b1ff53025b1bb0a9b2e25d50ecf2a01e57aa9e0)

FetchContent_MakeAvailable(odc_webui_jquery odc_webui_bootstrap odc_webui_popper
	odc_webui_datatables odc_webui_datatables_style odc_webui_treeview odc_webui_ace)

# Stage only assets used by the UI and their licenses. configure_file tracks
# changes to locally supplied sources and fails if an expected asset is absent.
set(WEBUI_VENDOR_DIR "${CMAKE_CURRENT_BINARY_DIR}/web-vendor")
file(REMOVE_RECURSE "${WEBUI_VENDOR_DIR}")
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
# Bootstrap bundles Popper; ship its upstream license alongside Bootstrap's.
webui_stage("${odc_webui_popper_SOURCE_DIR}/LICENSE.md" "licenses/popper.txt")
webui_stage("${odc_webui_datatables_SOURCE_DIR}/js/dataTables.min.js" "datatables/js/dataTables.min.js")
webui_stage("${odc_webui_datatables_SOURCE_DIR}/License.txt" "licenses/datatables.txt")
webui_stage("${odc_webui_datatables_style_SOURCE_DIR}/css/dataTables.dataTables.min.css" "datatables/css/dataTables.dataTables.min.css")
webui_stage("${odc_webui_datatables_style_SOURCE_DIR}/License.txt" "licenses/datatables-style.txt")
webui_stage("${odc_webui_treeview_SOURCE_DIR}/dist/bootstrap-treeview.min.js" "treeview/bootstrap-treeview.min.js")
webui_stage("${odc_webui_treeview_SOURCE_DIR}/LICENSE" "licenses/bootstrap-treeview.txt")
foreach(_file ace.js mode-lua.js theme-cloud9_night.js worker-lua.js ext-searchbox.js)
	webui_stage("${odc_webui_ace_SOURCE_DIR}/src-min-noconflict/${_file}" "ace/${_file}")
endforeach()
webui_stage("${odc_webui_ace_SOURCE_DIR}/LICENSE" "licenses/ace.txt")
