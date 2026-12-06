/* Platform detection (loader/core/platform.c): the Steam Deck rule. */
#include "platform.h"
#include "test.h"

/* Issue 2 came from a Steam Deck whose log said "Windows 10", because Proton reports Windows. The
 * Deck is Wine plus Steam's SteamDeck=1, or Wine on the Deck's 1280x800 screen; Windows never is. */
static void steam_deck_rule(void)
{
    CHECK(platform_is_steam_deck(1, "1", 1280, 800));
    CHECK(platform_is_steam_deck(1, "1", 2560, 1440)); /* docked to a monitor */
    CHECK(platform_is_steam_deck(1, "", 1280, 800));   /* launched outside Steam */
    CHECK(platform_is_steam_deck(1, NULL, 1280, 800));
    CHECK(!platform_is_steam_deck(1, "", 1920, 1080)); /* a Linux PC */
    CHECK(!platform_is_steam_deck(1, "0", 1920, 1080));
    CHECK(!platform_is_steam_deck(0, "1", 1280, 800)); /* Windows, even on a Deck-sized screen */
    CHECK(!platform_is_steam_deck(0, NULL, 1280, 800));
}

void test_platform(void)
{
    steam_deck_rule();
}
