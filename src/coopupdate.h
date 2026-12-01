#ifndef COOPUPDATE_H_INCLUDED
#define COOPUPDATE_H_INCLUDED

#include <string>

class UserData;

// In-game updater for the other players' copies (not for the dev folders):
// only active if the game folder has update_url.txt with the folder URL
// where version.txt and UA_coop_update.zip are.
namespace CoopUpdate
{
    void Init();                    // at start: remove what the last update replaced, check the server
    void Frame(UserData *usr);      // every menu frame: offer, progress bar, install
    bool Offer(UserData *usr, const std::string &line1); // joining a host with another version
    bool Busy();                    // the updater has the message box
    void RelaunchIfPending();       // end of main(): start the new exe
    // "playable-2026-11-02-226-g42bfe95" (or with text before it) -> "226": the full name did not fit
    // in the message box (08-11)
    std::string ShortVersion(const std::string &v);
}

#endif
