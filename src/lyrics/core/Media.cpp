// LyricsFlow port - song clock. Logic ported from LyricsFlow v2.0 MediaManager/Track (374m, MIT); see Media.h.
#include "lyrics/core/Media.h"

#include <algorithm>
#include <cstdlib>

#include "lyrics/core/Text.h"

namespace bf::lyrics {

int64_t Track::positionNow(int64_t nowNs) const {
    int64_t p = s.positionMs;
    if (s.playing) p += (nowNs - sampledAtNs) / 1000000;
    if (s.durationMs > 0) p = std::min(p, s.durationMs);
    return p;
}
std::string Track::key() const { return text::toLower(s.artist + std::string(1, '\0') + s.title); }

std::vector<MediaEvent> SongClock::poll(MediaSample const* in, int64_t nowNs) {
    std::vector<MediaEvent> ev;
    if (!in || text::trim(in->title).empty()) {
        if (mHave) {
            if (mMissingSinceNs < 0) mMissingSinceNs = nowNs;
            if (nowNs - mMissingSinceNs > 2500LL * 1000000) {
                ev.push_back(MediaEvent::Stop);
                mHave    = false;
                mLastKey.clear();
            }
        }
        return ev;
    }
    Track t;
    t.s             = *in;
    t.s.title       = text::trimmed(t.s.title);
    t.s.artist      = text::trimmed(t.s.artist);
    t.s.album       = text::trimmed(t.s.album);
    t.s.durationMs  = std::max<int64_t>(0, t.s.durationMs);
    t.s.positionMs  = std::max<int64_t>(0, t.s.positionMs);
    t.sampledAtNs   = nowNs;
    mMissingSinceNs = -1;
    std::string key = t.key();
    if (!mHave || key != mLastKey) {
        mLastKey         = key;
        mLastPlaying     = t.s.playing;
        mPausedUpdatedFt = t.s.playing ? -2 : t.s.updatedFt;
        mStable          = 0;
        mLastOffset      = INT64_MIN;
        mCoarseRun       = 0;
        mCoarseFt        = -1;
        mCoarseRaw       = -1;
        mTrack           = t;
        mHave            = true;
        ++mSongSeq;
        ev.push_back(MediaEvent::Song);
        mLastPollNs = nowNs;
        return ev;
    }
    Track const prev  = mTrack;
    bool const  fresh = t.s.updatedFt > 0 && t.s.updatedFt != mPausedUpdatedFt;
    // [Whole-second apps, 2026-12-30] Apple Music (and others) publish the position as a whole number of seconds,
    // about once a second: 46000, 47000, ... The real position is anywhere in that second - the report is up to a
    // second BEHIND, and how far behind creeps (their timer is not exactly a second: logs/lyrics_clock.txt showed the
    // report losing ~10 ms a second, then skipping a whole second to catch up). The old rule took every such update
    // for a seek and pulled our clock back onto it whenever they were 250 ms apart: the lyrics ran late by anything
    // up to a second, a different amount every half minute (Novak had dialled in +1600 ms by hand, and it never held).
    // What such a report really says is a bound: at this moment the song is AT LEAST here, and less than a second
    // further. So for these apps our own clock runs on, and a report only moves it when it breaks that bound:
    //  * the report is ahead of us  -> we were late: step forward onto it (right after one of their catch-up skips
    //    the report is exact to a few ms - that is where the clock locks on);
    //  * the report is more than a second behind us, or the position jumped (a real seek) -> take the report.
    bool coarseKept = false;
    if (t.s.playing && prev.s.playing && t.s.rawPositionMs >= 0 && t.s.updatedFt > 0) {
        if (t.s.updatedFt != mCoarseFt) {   // a new update from the app
            bool const whole = t.s.rawPositionMs % 1000 == 0;
            int64_t const dRaw = mCoarseRaw >= 0 ? t.s.rawPositionMs - mCoarseRaw : 0;
            int64_t const dMs  = mCoarseFt > 0 ? (t.s.updatedFt - mCoarseFt) / 10000 : 0;
            bool const jumped = mCoarseRaw >= 0 && std::llabs(dRaw - dMs) > 1500;   // not the song simply playing on
            mCoarseRun = whole ? (jumped ? 1 : mCoarseRun + 1) : 0;
            mCoarseFt = t.s.updatedFt; mCoarseRaw = t.s.rawPositionMs;
            if (jumped || mForceSync) mCoarseRun = std::min(mCoarseRun, 1);     // a seek: the report is all we know now
        }
        if (mCoarseRun >= 3) {
            int64_t const ours = prev.positionNow(nowNs);
            int64_t const lo   = t.s.positionMs;                                 // the song is at least here
            if (ours >= lo - 12 && ours <= lo + 1012) {                          // inside the bound: our clock stands
                t.s.positionMs = prev.s.positionMs;
                t.sampledAtNs  = prev.sampledAtNs;
            }                                                                    // else: t (the report, as of now) is taken
            mStable = 0; mLastOffset = INT64_MIN;
            coarseKept = true;
        }
    } else if (!t.s.playing) {
        mCoarseFt = -1; mCoarseRaw = -1;   // (paused: the next update after resuming says nothing about a seek)
    }
    if (coarseKept) {
    } else if (t.s.playing) {
        if (prev.s.playing) {
            int64_t ours    = prev.positionNow(nowNs);
            int64_t offset  = t.s.positionMs - ours;
            int64_t sinceMs = mLastPollNs > 0 ? (nowNs - mLastPollNs) / 1000000 : 250;
            if (mLastOffset != INT64_MIN && std::llabs(offset - mLastOffset) <= 60 + sinceMs / 5) ++mStable;
            else mStable = 0;
            mLastOffset  = offset;
            int64_t diff = std::llabs(offset);
            bool    seek = prev.s.rawPositionMs >= 0 && t.s.rawPositionMs >= 0 && std::llabs(t.s.rawPositionMs - prev.s.rawPositionMs) > 400 &&
                        t.s.updatedFt != prev.s.updatedFt;
            bool trusted = (seek && mStable >= 1) || (fresh && mStable >= 2);
            if (trusted && diff > (mForceSync ? 120 : 250)) {
                mLastOffset = 0; // re-sync: take Windows' position as of now
            } else { // keep our own clock (Track.keepClock)
                t.s.positionMs = prev.s.positionMs;
                t.sampledAtNs  = prev.sampledAtNs;
            }
        } else {
            mStable     = 0;
            mLastOffset = INT64_MIN;
            if (!fresh && t.s.rawPositionMs >= 0) { // resumed: continue from where we paused unless Windows moved far
                int64_t from   = std::llabs(t.s.rawPositionMs - prev.s.positionMs) < 3000 ? prev.s.positionMs : t.s.rawPositionMs;
                t.s.positionMs = from;
                t.sampledAtNs  = nowNs;
            }
        }
    }
    mLastPollNs = nowNs;
    mForceSync  = false;
    if (!t.s.playing) mPausedUpdatedFt = t.s.updatedFt;
    mTrack = t;
    if (t.s.playing != mLastPlaying) ev.push_back(t.s.playing ? MediaEvent::Resume : MediaEvent::Pause);
    mLastPlaying = t.s.playing;
    return ev;
}

int64_t SongClock::positionRaw(int64_t nowNs) const { return mHave ? mTrack.positionNow(nowNs) : -1; }
// [BF] How far behind the sound a player's reported position runs. Apple Music for Windows reports whole seconds, late:
// measured in game on 2026-12-31 (4K capture with the PC's sound, "Sunflower", seven lines against the vocal's entries)
// the lines landed 0.3 s before the word with +1600 ms and would have been 1.3 s late with none - the number Novak had
// dialled in by ear. It is built in now, so a new install is right without touching "Timing"; the Timing setting and
// the per-song offsets still add on top.
int64_t appLagMs(std::string const& sourceApp) { return sourceApp == "Apple Music" ? 1600 : 0; }
int64_t SongClock::position(int64_t nowNs, Config const& cfg) const {
    if (!mHave) return -1;
    auto    it  = cfg.songOffsets.find(mTrack.key());
    int64_t own = it == cfg.songOffsets.end() ? 0 : it->second;
    return std::max<int64_t>(0, mTrack.positionNow(nowNs) + appLagMs(mTrack.s.sourceApp) + cfg.syncOffsetMs + own);
}

// [BF] Apple Music for Windows (Microsoft Store app "AppleInc.AppleMusicWin_...!App"; iTunes too).
bool isAppleMusicApp(std::string const& appId) {
    std::string a = text::toLower(appId);
    return text::contains(a, "applemusic") || text::contains(a, "itunes");
}

// [BF] Apple Music on Windows reports odd SMTC metadata: the artist can be empty (album artist holds it) or come as
// "Artist \u2014 Album" in one field. Titles are real song titles, so no YouTube-style "Artist - Song" split.
void cleanAppleMusic(MediaSample& m) {
    static constexpr std::string_view kSep = " \xE2\x80\x94 "; // " em-dash "
    if (size_t i = m.artist.find(kSep); i != std::string::npos && i > 0) {
        std::string album = text::trimmed(std::string_view(m.artist).substr(i + kSep.size()));
        m.artist          = text::trimmed(std::string_view(m.artist).substr(0, i));
        if (m.album.empty()) m.album = album;
    }
}

bool sourceMatches(Source src, std::string const& appId) {
    std::string a = text::toLower(appId);
    if (src == Source::Any) return true;
    if (src == Source::Spotify) return text::contains(a, "spotify");
    if (src == Source::AppleMusic) return isAppleMusicApp(appId);
    static char const* browsers[] = {"chrome", "msedge", "edge", "firefox", "308046b0af4a39cb", "opera", "brave", "vivaldi", "yandex", "arc", "zen"};
    bool browser = false;
    for (auto b : browsers)
        if (text::contains(a, b)) browser = true;
    // LyricsFlow 1.0: YT Music = its desktop app or a browser tab; SoundCloud plays in a browser (or its own app)
    bool const ytMusicApp = text::contains(a, "youtube music") || text::contains(a, "youtube-music") || text::contains(a, "music.youtube") || text::contains(a, "ytmusic");
    if (src == Source::YtMusic) return ytMusicApp || browser;
    if (src == Source::SoundCloud) return browser || text::contains(a, "soundcloud");
    return browser || text::contains(a, "youtube");
}

} // namespace bf::lyrics
