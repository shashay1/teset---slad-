// The panel's Clear, one per profile (Panel.h). The saved profiles are one file per scene stage (Profiles.h
// StageFileName: <stage>.ini), each holding up to five "[Profile N]" sections - profile N is the same profile on every
// stage (the profile key and the panel put it on whatever stage plays), so clearing it takes its section out of every
// stage file of the profiles folder. Nothing is deleted:
//   ...\SKSE\<name>\Profiles\                                 the stage files (main.cpp ProfileDir)
//   ...\SKSE\<name>\Cleared profiles\<stamp> profile N\       each stage file the clear changed, MOVED here as it was
//                                                             (<stamp> = the local time as yyyy-mm-dd hh-mm-ss; the same second again: " 2")
// and in its place the same file without its [Profile N] section(s) - every other byte as it was (the other profiles,
// comments, line ends); a file that held no other profile goes into the backup whole. Each stage file is changed all or
// nothing: the shortened copy is written beside it, the original moved out, the copy moved in - any step refused, the
// original stays (comes back). A file held open elsewhere is counted and left as it is; files without profile N are
// never touched.
// Undo (the panel's, while it stays open) puts each file back byte for byte when nothing changed it since; one changed
// since (saved again, another profile cleared) gets its [Profile N] section(s) put back in, everything else as it is now -
// unless it holds a profile N again (saved after the clear): that one stays, the older copy stays in the backup.
// main.cpp's side: ClearProfileFiles(ProfileDir(), ProfileDir().parent_path() / "Cleared profiles", BackupStamp(local
// time), N), then the cache of what the files hold dropped and - N in use - put on everyone again; UndoClear(ProfileDir(),
// that ClearResult) the same way back, then the ClearResult forgotten (one undo per clear).
// std::filesystem plus two Windows calls; no game types.
#pragma once

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace SP
{
    constexpr int kStageSlots = 5;   // the profiles of a stage (Profiles.h kProfileSlots)

    // ------------------------------------------------------------------------------------------------ a stage file's text
    // Its sections as Profiles.h ParseStage reads them: a line whose trimmed text starts with '[' opens a section;
    // "[Profile N]" (N 1..5) is profile N's, any other one a section of something else. A section owns the blank lines
    // right before its head, its head, and every line up to the next section's (or the end): taking one out leaves the
    // text exactly as Profiles.h WriteStage would write it without that profile.
    namespace StageText
    {
        // ParseStage's trim: spaces / tabs in front; spaces, tabs and a CR behind
        inline std::string_view Trim(std::string_view s)
        {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
            return s;
        }
        // the profile a line (without its '\n') heads: 1..5; 0 a section of something else; -1 no section's head
        inline int HeadOf(std::string_view a_line)
        {
            const std::string_view l = Trim(a_line);
            if (l.empty() || l.front() != '[') return -1;
            if (l.size() <= 10 || l.back() != ']' || l.substr(0, 9) != "[Profile ") return 0;
            const std::string_view in = Trim(l.substr(9, l.size() - 10));
            if (in.empty() || in.size() > 6) return 0;
            int n = 0;
            for (char c : in) {
                if (c < '0' || c > '9') return 0;
                n = n * 10 + (c - '0');
            }
            return n >= 1 && n <= kStageSlots ? n : 0;
        }

        struct Section
        {
            int         profile = 0;   // 1..5; 0 a section of something else
            std::size_t begin = 0;     // its first byte (the blank lines before its head are its own)
            std::size_t end = 0;       // one past its last byte: the next section's begin, or the end of the text
        };
        inline std::vector<Section> Sections(std::string_view a_text)
        {
            std::vector<Section> out;
            std::size_t          at = 0, afterText = 0;   // afterText: the end of the last line that isn't blank
            while (at < a_text.size()) {
                const std::size_t nl = a_text.find('\n', at);
                const std::size_t lineEnd = nl == std::string_view::npos ? a_text.size() : nl;
                const std::size_t next = nl == std::string_view::npos ? a_text.size() : nl + 1;
                const std::string_view line = a_text.substr(at, lineEnd - at);
                if (const int head = HeadOf(line); head >= 0) {
                    if (!out.empty()) out.back().end = afterText;
                    out.push_back({ head, afterText, a_text.size() });
                }
                if (!Trim(line).empty()) afterText = next;
                at = next;
            }
            return out;
        }
        // the text holds profile a_profile (1..5) / any profile at all (a_profile 0)
        inline bool Has(std::string_view a_text, int a_profile)
        {
            for (const auto& s : Sections(a_text))
                if (a_profile ? s.profile == a_profile : s.profile > 0) return true;
            return false;
        }
        // the text without profile a_profile's sections (a_profile 0: without every profile's); a_taken gets them, in order
        inline std::string Without(std::string_view a_text, int a_profile, std::string* a_taken = nullptr)
        {
            std::string out;
            std::size_t from = 0;
            for (const auto& s : Sections(a_text)) {
                if (a_profile ? s.profile != a_profile : s.profile <= 0) continue;
                out.append(a_text.substr(from, s.begin - from));
                if (a_taken) a_taken->append(a_text.substr(s.begin, s.end - s.begin));
                from = s.end;
            }
            out.append(a_text.substr(from));
            return out;
        }
        // profile a_profile's sections (Without's a_taken) put into a text: before the first profile numbered higher, else
        // at the end - where WriteStage puts it
        inline std::string Insert(std::string_view a_text, std::string_view a_taken, int a_profile)
        {
            if (a_taken.empty()) return std::string(a_text);
            const bool        crlf = a_text.find("\r\n") != std::string_view::npos || (a_text.find('\n') == std::string_view::npos && a_taken.find("\r\n") != std::string_view::npos);
            const char* const nl = crlf ? "\r\n" : "\n";
            std::size_t       at = a_text.size();
            for (const auto& s : Sections(a_text))
                if (s.profile > a_profile) {
                    at = s.begin;
                    break;
                }
            std::string out(a_text.substr(0, at));
            if (!out.empty() && out.back() != '\n') out += nl;   // (a last line without its line end)
            out.append(a_taken);
            if (at < a_text.size() && out.back() != '\n') out += nl;
            out.append(a_text.substr(at));
            return out;
        }
    }

    // ------------------------------------------------------------------------------------------------ files
    // a stage file (<stage>.ini; a <stage>.ini.tmp a save left behind is not one)
    inline bool IsStageIni(const std::filesystem::path& a_p)
    {
        const std::wstring n = a_p.filename().wstring();
        if (n.size() <= 4) return false;
        const std::wstring_view e(n.data() + n.size() - 4, 4);
        for (std::size_t i = 0; i < 4; ++i) {
            wchar_t a = e[i];
            if (a >= L'A' && a <= L'Z') a = wchar_t(a - L'A' + L'a');
            if (a != L".ini"[i]) return false;
        }
        return true;
    }

    // a path as UTF-8 text for the log - never throws (path::string() can, for a name the code page can't hold)
    inline std::string PathText(const std::filesystem::path& a_p)
    {
        const std::wstring& w = a_p.native();
        if (w.empty()) return {};
        const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
        if (n <= 0) return "?";
        std::string s(std::size_t(n), '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
        return s;
    }

    // "yyyy-mm-dd hh-mm-ss" (a folder name: no colons)
    inline std::string BackupStamp(int y, int mo, int d, int h, int mi, int s)
    {
        char b[48];
        std::snprintf(b, sizeof(b), "%04d-%02d-%02d %02d-%02d-%02d", y, mo, d, h, mi, s);
        return b;
    }

    // a file or a folder moved / renamed on the same drive - refused when a_to is there already (never replaces)
    inline bool MoveNoReplace(const std::filesystem::path& a_from, const std::filesystem::path& a_to, std::error_code& a_ec)
    {
        if (::MoveFileExW(a_from.c_str(), a_to.c_str(), 0)) return a_ec.clear(), true;
        a_ec.assign(int(::GetLastError()), std::system_category());
        return false;
    }
    // ... in place of a_to (Undo only: a_to is a file the clear wrote, or one it just read)
    inline bool MoveReplace(const std::filesystem::path& a_from, const std::filesystem::path& a_to, std::error_code& a_ec)
    {
        if (::MoveFileExW(a_from.c_str(), a_to.c_str(), MOVEFILE_REPLACE_EXISTING)) return a_ec.clear(), true;
        a_ec.assign(int(::GetLastError()), std::system_category());
        return false;
    }

    inline bool ReadBytes(const std::filesystem::path& a_p, std::string& a_out)
    {
        std::ifstream in(a_p, std::ios::binary);
        if (!in) return false;
        a_out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        return !in.bad();
    }
    inline bool WriteBytes(const std::filesystem::path& a_p, std::string_view a_s)
    {
        std::ofstream out(a_p, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(a_s.data(), std::streamsize(a_s.size()));
        out.close();
        return !out.fail();
    }
    // the copy written beside a stage file before it is moved over it (never <stage>.ini.tmp: what a save left behind
    // stays as it is)
    inline std::filesystem::path BesideCopy(const std::filesystem::path& a_p) { return a_p.parent_path() / (a_p.filename().wstring() + L".clear.tmp"); }

    // a file's bytes written whole or not at all: beside it first, then moved over it
    inline bool WriteOver(const std::filesystem::path& a_p, std::string_view a_s, std::error_code& a_ec)
    {
        const std::filesystem::path tmp = BesideCopy(a_p);
        std::error_code             e;
        if (!WriteBytes(tmp, a_s)) {
            std::filesystem::remove(tmp, e);
            a_ec = std::make_error_code(std::errc::io_error);
            return false;
        }
        if (MoveReplace(tmp, a_p, a_ec)) return true;
        std::filesystem::remove(tmp, e);
        return false;
    }

    // ------------------------------------------------------------------------------------------------ clear / undo
    struct ClearedFile
    {
        std::wstring name;            // the stage file's name (in the profiles folder and in the backup)
        std::string  before;          // its bytes before the clear (the backup's copy)
        std::string  after;           // what the clear left in the profiles folder (whole: nothing)
        bool         whole = false;   // it held no other profile: the file itself went into the backup
    };
    struct ClearResult
    {
        int                      profile = 0;
        bool                     ok = false;   // every stage file holding the profile is cleared
        int                      found = 0;    // stage files holding it (and ones that couldn't be read: they may)
        int                      cleared = 0, failed = 0;
        std::filesystem::path    backup;       // <root>\<stamp> profile N ("" = nothing was moved)
        std::vector<ClearedFile> files;        // what Undo puts back
        std::string              error;        // the first error, for the log
    };
    struct UndoResult
    {
        bool        ok = false;   // everything the clear took out is back
        int         back = 0;     // stage files put back
        int         kept = 0;     // left as they are: they hold the profile again (saved since)
        int         failed = 0;   // couldn't be put back (the backup still has them)
        std::string error;
    };

    inline ClearResult ClearProfileFiles(const std::filesystem::path& a_dir, const std::filesystem::path& a_root, std::string_view a_stamp, int a_profile)
    {
        namespace fs = std::filesystem;
        ClearResult r;
        r.profile = a_profile;
        if (a_profile < 1 || a_profile > kStageSlots) return r.error = "no such profile", r;
        if (a_dir.empty() || a_root.empty()) return r.error = "no profiles folder", r;   // (never a path of the game's folder)
        auto fail = [&](const fs::path& a_f, const std::string& a_why) {
            ++r.failed;
            if (r.error.empty()) r.error = PathText(a_f.filename()) + ": " + a_why;
        };
        struct Todo
        {
            fs::path    path;
            std::string text;
        };
        std::vector<Todo> todo;
        std::error_code   ec;
        if (fs::is_directory(a_dir, ec))
            for (fs::directory_iterator it(a_dir, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code e2;
                if (!it->is_regular_file(e2) || !IsStageIni(it->path())) continue;
                std::string text;
                if (!ReadBytes(it->path(), text)) {   // (held open elsewhere: it may hold the profile)
                    ++r.found;
                    fail(it->path(), "it couldn't be read");
                    continue;
                }
                if (StageText::Has(text, a_profile)) todo.push_back({ it->path(), std::move(text) });
            }
        r.found += int(todo.size());
        if (todo.empty()) return r.ok = r.failed == 0, r;
        // a folder of its own for this clear
        const std::string name = std::string(a_stamp) + " profile " + std::to_string(a_profile);
        fs::path          b = a_root / name;
        for (int n = 2; fs::exists(b, ec) && n < 1000; ++n) b = a_root / (name + " " + std::to_string(n));
        if (!fs::exists(b, ec)) fs::create_directories(b, ec);
        if (ec || !fs::is_directory(b, ec) || !fs::is_empty(b, ec)) {
            r.failed += int(todo.size());
            if (r.error.empty()) r.error = "the backup folder couldn't be made" + (ec ? ": " + ec.message() : std::string());
            return r;
        }
        for (auto& t : todo) {
            ClearedFile f;
            f.name = t.path.filename().wstring();
            f.after = StageText::Without(t.text, a_profile);
            f.whole = !StageText::Has(f.after, 0);
            const fs::path  to = b / t.path.filename();
            std::error_code e;
            if (f.whole) {
                if (!MoveNoReplace(t.path, to, e)) {
                    fail(t.path, e.message());
                    continue;
                }
            } else {
                const fs::path tmp = BesideCopy(t.path);
                if (!WriteBytes(tmp, f.after)) {
                    fs::remove(tmp, e);
                    fail(t.path, "the shortened copy couldn't be written");
                    continue;
                }
                if (!MoveNoReplace(t.path, to, e)) {   // (held open elsewhere: left as it is)
                    std::error_code e3;
                    fs::remove(tmp, e3);
                    fail(t.path, e.message());
                    continue;
                }
                if (!MoveNoReplace(tmp, t.path, e)) {
                    std::error_code e3;
                    const bool      back = MoveNoReplace(to, t.path, e3);
                    fs::remove(tmp, e3);
                    if (back) {
                        fail(t.path, e.message());
                        continue;
                    }
                    // (the original couldn't come back either: it stays in the backup, and Undo tries again)
                    fail(t.path, e.message() + " - it is in the backup");
                    f.after.clear(), f.whole = true;
                    f.before = std::move(t.text);
                    r.files.push_back(std::move(f));
                    continue;
                }
            }
            f.before = std::move(t.text);
            r.files.push_back(std::move(f));
            ++r.cleared;
        }
        r.ok = r.failed == 0;
        if (!r.files.empty()) r.backup = b;
        else fs::remove(b, ec);   // (nothing moved: no empty backup left behind)
        return r;
    }

    // back as it was before a_c (see the top). Every file the clear took something from, one by one
    inline UndoResult UndoClear(const std::filesystem::path& a_dir, const ClearResult& a_c)
    {
        namespace fs = std::filesystem;
        UndoResult u;
        if (a_c.files.empty() || a_c.backup.empty()) return u.ok = true, u;   // nothing was moved
        if (a_dir.empty()) return u.failed = int(a_c.files.size()), u.error = "no profiles folder", u;   // (never a path of the game's folder)
        auto fail = [&](const std::wstring& a_f, const std::string& a_why) {
            ++u.failed;
            if (u.error.empty()) u.error = PathText(a_f) + ": " + a_why;
        };
        std::error_code ec;
        fs::create_directories(a_dir, ec);
        for (const auto& f : a_c.files) {
            const fs::path  live = a_dir / f.name, saved = a_c.backup / f.name;
            std::error_code e;
            const bool      there = fs::exists(live, e);
            std::string     now;
            if (there && !ReadBytes(live, now)) {
                fail(f.name, "it couldn't be read");
                continue;
            }
            if (f.whole ? !there : there && now == f.after) {
                // nothing changed it since: the file as it was, byte for byte (the backup's copy moved back - while it is
                // still what the clear read; else written from that, the backup's copy left as it is)
                std::string inBackup;
                if (ReadBytes(saved, inBackup) && inBackup == f.before && (there ? MoveReplace(saved, live, e) : MoveNoReplace(saved, live, e))) {
                    ++u.back;
                    continue;
                }
                if (there ? WriteOver(live, f.before, e) : WriteBytes(live, f.before)) {
                    ++u.back;
                    continue;
                }
                fail(f.name, e ? e.message() : "it couldn't be written");
                continue;
            }
            // changed since: its profile put back in, everything else as it is now (gone since: as it was, without its
            // profiles)
            const std::string base = there ? now : StageText::Without(f.before, 0);
            if (StageText::Has(base, a_c.profile)) {   // saved again since: the newer one stays
                ++u.kept;
                continue;
            }
            std::string taken;
            (void)StageText::Without(f.before, a_c.profile, &taken);
            if (WriteOver(live, StageText::Insert(base, taken, a_c.profile), e)) ++u.back;
            else fail(f.name, e.message());
        }
        if (u.kept && u.error.empty()) u.error = std::to_string(u.kept) + " left as they are - saved again since (the backup keeps the older)";
        u.ok = u.kept == 0 && u.failed == 0;
        fs::remove(a_c.backup, ec);   // (empty now; refused otherwise)
        return u;
    }
}
