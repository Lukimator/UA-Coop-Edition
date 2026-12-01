#ifndef ENGINE_MOVIE_H_INCLUDED
#define ENGINE_MOVIE_H_INCLUDED

#include <string>
#include <functional>
#include <SDL2/SDL.h>

namespace System
{

class TMovie
{
private:
struct Context;

public:
    ~TMovie();
    
    void Init();
    // keySkip: a key stops it; stopCheck: polled while playing, true stops it (COOP: the host skipped)
    void PlayMovie(const std::string &fname, int volume = 127, bool keySkip = true, std::function<bool()> stopCheck = nullptr);

private:
    TMovie();
    
    bool OpenFile(const std::string &fname);
    void Close();
    
    void ReadFrames();
    
    void ProcessFrame(uint32_t tm);
    void ProcessAudio();
    
    static int EventsWatcher(void *, SDL_Event *event);
    
public:
    static TMovie Instance;
private:
    Context *_ctx = NULL;
    bool _keySkip = true;
};  

static constexpr TMovie &Movie = TMovie::Instance;
    
}

#endif