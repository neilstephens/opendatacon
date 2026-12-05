/* A legacy C API library without the optional release-version symbol. */
#if defined(_WIN32)
__declspec(dllexport)
#endif
const char* odc_c_api_version(void)
{
	return "1.0";
}
