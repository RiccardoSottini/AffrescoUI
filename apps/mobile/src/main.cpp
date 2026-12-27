/// @file
/// The player's program on iOS and Android: SDL calls main() once the system has started it.

#include "Phone.hpp"
#include "Player.hpp"

#include <affresco/core/Log.hpp>

#include <SDL3/SDL_main.h>

#include <cstdlib>
#include <exception>
#include <memory>
#include <string>

/// Shows the player.
/// @return EXIT_SUCCESS, or EXIT_FAILURE if it can't start.
int main(int /*argc*/, char* /*argv*/[]) {
	try {
		affresco::Application application;
		const std::unique_ptr<player::Phone> phone = player::createPhone(application);
		player::Player(application, *phone).run();
	} catch(const std::exception& error) {
		affresco::log(affresco::LogLevel::Error, std::string("player: ") + error.what());
		return EXIT_FAILURE;
	}
	return EXIT_SUCCESS;
}
