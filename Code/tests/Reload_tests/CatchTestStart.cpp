/*	opendatacon
 *
 *	Copyright (c) 2014:
 *
 *		DCrip3fJguWgVCLrZFfA7sIGgvx1Ou3fHfCxnrz4svAi
 *		yxeOtDhDCXf1Z4ApgXvX5ahqQmzRfJ2DoX8S05SqHA==
 *
 *	Licensed under the Apache License, Version 2.0 (the "License");
 *	you may not use this file except in compliance with the License.
 *	You may obtain a copy of the License at
 *
 *		http://www.apache.org/licenses/LICENSE-2.0
 *
 *	Unless required by applicable law or agreed to in writing, software
 *	distributed under the License is distributed on an "AS IS" BASIS,
 *	WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *	See the License for the specific language governing permissions and
 *	limitations under the License.
 */
/*
 * CatchTestStart.cpp
 *
 *  Author: Neil Stephens
 */

#define CATCH_CONFIG_RUNNER

#include <catch.hpp>
#include <string>
#include <vector>

int main( int argc, char* argv[] )
{
	//the other test programs take a log level first: it's accepted and ignored here (the tests' configs set their own)
	auto is_valid_level = [](const std::string& arg)
				    {
					    return arg == "trace" || arg == "debug" || arg == "info" || arg == "warning" ||
					           arg == "error" || arg == "critical" || arg == "off";
				    };
	std::vector<char*> args {argv[0]};
	for(int i = (argc > 1 && is_valid_level(argv[1])) ? 2 : 1; i < argc; ++i)
		args.push_back(argv[i]);

	return Catch::Session().run(static_cast<int>(args.size()), args.data());
}
