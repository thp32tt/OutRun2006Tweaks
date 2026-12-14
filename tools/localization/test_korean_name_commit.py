"""Run the real Korean name composer, dispatch and sidecar code without a game.

The host test supplies a synthetic stock object, simplified settings/registers and
a local stand-in for the Win32 file move. It never loads game code or real saves.
"""
from pathlib import Path
import os
import shlex
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "src" / "hooks_localization.cpp"

BEFORE = r'''
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <new>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
namespace Settings { bool KoreanTextOverlayTest = true, OverlayEnabled = true; }
namespace Module {
    fs::path ExePath;
    template<typename T> T* exe_ptr(uintptr_t offset) {
        // The reachable Space key (0x25) reads slot 0x24. Supply exactly
        // the stock page 3 and 4 slots used here; other table data is absent.
        static uint8_t space = 0x20;
        if (offset == 0x24C81B + 3 * 0x25 + 0x24 ||
            offset == 0x24C81B + 4 * 0x25 + 0x24)
            return reinterpret_cast<T*>(&space);
        return nullptr;
    }
}
namespace spdlog {
    template<typename... T> void error(T&&...) {}
    template<typename... T> void warn(T&&...) {}
    template<typename... T> void info(T&&...) {}
}
struct SafetyHookContext { uintptr_t esi; uint32_t eax; };
using DWORD = unsigned long;
constexpr int MOVEFILE_REPLACE_EXISTING = 1, MOVEFILE_WRITE_THROUGH = 2;
DWORD GetLastError() { return 5; }
static bool rejectMove = false;
static int moveAttempts = 0;
static bool MoveFileExW(const fs::path& from, const fs::path& to, int) {
    ++moveAttempts;
    if (rejectMove) return false;
    std::error_code ec;
    fs::rename(from, to, ec);
    return !ec;
}
namespace KoreanRuntime {
    static bool TranslationsLoaded = true;
'''

AFTER = r'''
}
using namespace KoreanRuntime;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

struct Editor {
    alignas(8) std::array<unsigned char, 0x780> storage{};
    uintptr_t object() { return reinterpret_cast<uintptr_t>(storage.data()); }
    char* buffer() { return KoreanNameEntryBuffer(object()); }
    int16_t& length() { return *KoreanNameEntryCurrentLength(object()); }
    uint32_t& page() { return *reinterpret_cast<uint32_t*>(object() + 0xEC); }
    Editor() {
        new (storage.data() + NameEntryPageOffset) uint32_t(1);
        new (storage.data() + NameEntryCurrentLengthOffset) int16_t(0);
        // Mirror the verified local-name descriptor, independent of the
        // production constants. The stock runtime stores these as WORD/WORD/DWORD.
        setLayout(1, 16, 0);
    }
    void setLayout(int16_t minimum, int16_t capacity, uint32_t flags) {
        new (storage.data() + 0x6F8) int16_t(minimum);
        new (storage.data() + 0x6FA) int16_t(capacity);
        new (storage.data() + 0x708) uint32_t(flags);
    }
    void reload(const std::string& name) {
        CHECK(name.size() <= NativePlayerNamePayloadBytes);
        std::memset(buffer(), 0, NativePlayerNameFieldBytes);
        std::memcpy(buffer(), name.data(), name.size());
        length() = static_cast<int16_t>(name.size());
    }
    uint32_t select(uint32_t selection) {
        SafetyHookContext ctx{object(), selection};
        InterceptKoreanNameEntry(ctx);
        return ctx.eax;
    }
    void type(const char* keys) {
        for (; *keys; ++keys) {
            CHECK(*keys >= 'a' && *keys <= 'z');
            CHECK(select(10u + *keys - 'a') == NameEntrySuppressedSelection);
        }
    }
};

static void expectNoPending() {
    CHECK(KoreanNameEntryActiveObject == 0);
    CHECK(KoreanNameEntryComposer.Empty());
    CHECK(KoreanPlayerNamePreviewUtf8.empty());
}

static void checkSavedName(Editor& e, const std::string& expected) {
    const auto alias = MakeKoreanPlayerNameAlias(expected, 0);
    CHECK(alias.size() == 14 && alias != KoreanPlayerNamePreviewAlias);
    CHECK(std::string(e.buffer()) == alias && e.length() == 14);
    std::ifstream in(KoreanPlayerNameSidecarPath(), std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(in), {}};
    CHECK(bytes == alias + "\t" + expected + "\n");
    // Force lookup through a new on-disk sidecar load, not the writer's cache.
    AliasToKoreanPlayerName.clear();
    KoreanPlayerNameToAlias.clear();
    KoreanPlayerNameSidecarLoaded = false;
    std::string resolved;
    CHECK(LookupKoreanPlayerName(e.buffer(), resolved) && resolved == expected);
    expectNoPending();
}

static void checkLiteralThenR(Editor& e, uint32_t key, char literal, bool caps) {
    e.reload("");
    e.page() = caps ? 4u : 3u;
    CHECK(e.select(key) == NameEntrySuppressedSelection);
    CHECK(e.length() == 1 && KoreanPlayerNamePreviewUtf8 == std::string(1, literal));
    CHECK(e.page() == (caps ? 4u : 1u));
    e.type("r");
    CHECK(KoreanPlayerNamePreviewUtf8 == std::string(1, literal) + (caps ? u8"ㄲ" : u8"ㄱ"));
    CHECK(e.page() == (caps ? 4u : 1u));
    CHECK(moveAttempts == 0);
}

static void exercise(const std::string& test) {
    Editor e;
    if (test == "shift_digits" || test == "caps_literals") {
        const bool caps = test == "caps_literals";
        for (uint32_t i = 0; i < 10; ++i)
            checkLiteralThenR(e, i, "1234567890"[i], caps);
        if (caps) checkLiteralThenR(e, 0x25, ' ', true);
        return;
    }
    if (test == "shift_space") {
        checkLiteralThenR(e, 0x25, ' ', false);
        return;
    }
    if (test == "shift_letter") {
        e.page() = 3;
        e.type("r");
        CHECK(e.page() == 1 && KoreanPlayerNamePreviewUtf8 == u8"ㄲ");
        return;
    }
    if (test == "shift_full") {
        for (int i = 0; i < 15; ++i) CHECK(e.select(0) == NameEntrySuppressedSelection);
        CHECK(e.length() == 15);
        e.page() = 3;
        const auto before = e.storage;
        for (uint32_t key : {0u, 9u, 0x25u, 27u}) {
            CHECK(e.select(key) == NameEntrySuppressedSelection);
            CHECK(e.storage == before && KoreanPlayerNamePreviewUtf8 == std::string(15, '1'));
        }
        return;
    }
    if (test == "shift_controls") {
        e.page() = 3;
        const auto before = e.storage;
        CHECK(e.select(NameEntryBackspaceSelection) == NameEntrySuppressedSelection);
        for (uint32_t key = 0x27; key <= 0x2B; ++key) CHECK(e.select(key) == key);
        CHECK(e.storage == before && moveAttempts == 0);
        return;
    }
    if (test == "account_short" || test == "account_long") {
        // A dummy marker, never a real account or input. The native editor
        // must receive every selection with its entire object unchanged.
        const bool shortField = test == "account_short";
        e.setLayout(shortField ? 4 : 6, shortField ? 8 : 16, 0x12);
        e.reload("MARK");
        for (uint32_t page = 1; page <= 5; ++page) {
            new (e.storage.data() + NameEntryPageOffset) uint32_t(page);
            for (uint32_t selection = 0; selection <= 0x2C; ++selection) {
                const auto before = e.storage;
                const auto result = e.select(selection);
                CHECK(e.storage == before);
                CHECK(result == selection);
                expectNoPending();
                CHECK(!KoreanPlayerNameSidecarLoaded && moveAttempts == 0);
                CHECK(AliasToKoreanPlayerName.empty() && KoreanPlayerNameToAlias.empty());
            }
        }
        CHECK(!fs::exists(KoreanPlayerNameSidecarPath()));
        return;
    }
    if (test == "account_reuse") {
        // Simulate same-address reuse with a matching transient preview.
        // Seed an in-memory local-name mapping so even an unguarded END
        // cannot create any sidecar data during this regression.
        e.type("gksrmf");
        const auto name = KoreanNameEntryComposer.Utf8();
        const auto alias = MakeKoreanPlayerNameAlias(name, 0);
        KoreanPlayerNameSidecarLoaded = true;
        AliasToKoreanPlayerName[alias] = name;
        KoreanPlayerNameToAlias[name] = alias;
        for (const bool shortField : {true, false}) {
            e.setLayout(shortField ? 4 : 6, shortField ? 8 : 16, 0x12);
            const auto before = e.storage;
            CHECK(e.select(NameEntryEndSelection) == NameEntryEndSelection);
            CHECK(e.storage == before && KoreanNameEntryActiveObject == e.object());
            CHECK(KoreanNameEntryComposer.Utf8() == name && KoreanPlayerNamePreviewUtf8 == name);
            CHECK(AliasToKoreanPlayerName.size() == 1 && KoreanPlayerNameToAlias.size() == 1);
            CHECK(moveAttempts == 0 && !fs::exists(KoreanPlayerNameSidecarPath()));
        }
        return;
    }
    if (test == "layout_controls") {
        // The observed second 16-byte layout stays unchanged. The other two
        // are synthetic near-misses, not additional claims about game menus.
        e.setLayout(0, 16, 0);
        e.type("gks");
        CHECK(KoreanPlayerNamePreviewUtf8 == u8"한");
        e.setLayout(1, 16, 0x12);
        e.type("rmf");
        CHECK(KoreanPlayerNamePreviewUtf8 == u8"한글");
        e.setLayout(6, 16, 0);
        CHECK(e.select(NameEntryBackspaceSelection) == NameEntrySuppressedSelection);
        CHECK(KoreanPlayerNamePreviewUtf8 == u8"한그");
        CHECK(!fs::exists(KoreanPlayerNameSidecarPath()) && moveAttempts == 0);
        return;
    }
    if (test == "stock") {
        e.reload("PLAYER");
        auto before = e.storage;
        CHECK(e.select(NameEntryEndSelection) == NameEntryEndSelection);
        CHECK(e.storage == before && moveAttempts == 0);
        return;
    }
    e.type("gksrmf"); // standard 2-beolsik: 한글
    CHECK(KoreanNameEntryComposer.Utf8() == u8"한글");
    CHECK(e.length() == 2 && std::string(e.buffer()) == KoreanPlayerNamePreviewAlias);
    if (test == "commit") {
        CHECK(moveAttempts == 0 && !fs::exists(KoreanPlayerNameSidecarPath()));
        CHECK(e.select(NameEntryEndSelection) == NameEntryEndSelection);
        CHECK(moveAttempts == 1);
        CHECK(std::string(e.buffer()) == "KERQHULXW3BP32");
        checkSavedName(e, u8"한글");
        CHECK(e.select(NameEntryEndSelection) == NameEntryEndSelection);
        CHECK(moveAttempts == 1);
    } else if (test == "blank_reentry_commit") {
        // The parent cancels and presents a fresh, blank name on the same object.
        e.reload("");
        e.type("gks");
        CHECK(e.length() == 1 && KoreanPlayerNamePreviewUtf8 == u8"한");
        CHECK(std::string(e.buffer()) == KoreanPlayerNamePreviewAlias);
        CHECK(moveAttempts == 0 && !fs::exists(KoreanPlayerNameSidecarPath()));
        CHECK(e.select(NameEntryEndSelection) == NameEntryEndSelection);
        CHECK(moveAttempts == 1);
        checkSavedName(e, u8"한");
    } else if (test == "delete_to_empty") {
        for (int i = 0; i < 16 && e.length(); ++i)
            CHECK(e.select(NameEntryBackspaceSelection) == NameEntrySuppressedSelection);
        CHECK(e.length() == 0 && e.buffer()[0] == '\0');
        auto before = e.storage;
        CHECK(e.select(NameEntryEndSelection) == NameEntryEndSelection);
        CHECK(e.storage == before && moveAttempts == 0);
        CHECK(!fs::exists(KoreanPlayerNameSidecarPath()));
        CHECK(KoreanPlayerNamePreviewUtf8.empty());
    } else if (test == "failed_save_retry") {
        rejectMove = true;
        CHECK(e.select(NameEntryEndSelection) == NameEntrySuppressedSelection);
        CHECK(!fs::exists(KoreanPlayerNameSidecarPath()));
        CHECK(KoreanPlayerNamePreviewUtf8 == u8"한글" && e.length() == 2);
        CHECK(std::string(e.buffer()) == KoreanPlayerNamePreviewAlias);
        rejectMove = false;
        CHECK(e.select(NameEntryEndSelection) == NameEntryEndSelection);
        CHECK(moveAttempts == 2);
        checkSavedName(e, u8"한글");
    } else if (test == "reload_then_edit") {
        e.reload("NEW");
        e.type("gks");
        CHECK(e.select(NameEntryEndSelection) == NameEntryEndSelection);
        checkSavedName(e, u8"NEW한");
    } else if (test == "reload_token_edit") {
        // The stock ASCII name collides with the reserved preview bytes.
        // Its stock length is 14, unlike the prior two-codepoint preview.
        e.reload(KoreanPlayerNamePreviewAlias);
        CHECK(e.length() == 14);
        CHECK(e.select(NameEntryBackspaceSelection) == NameEntrySuppressedSelection);
        const auto edited = std::string(KoreanPlayerNamePreviewAlias).substr(0, 13);
        CHECK(KoreanNameEntryComposer.Utf8() == edited && e.length() == 13);
        CHECK(KoreanPlayerNamePreviewUtf8 == edited && moveAttempts == 0);
        CHECK(e.select(NameEntryEndSelection) == NameEntryEndSelection);
        checkSavedName(e, edited);
    } else if (test == "fourteen_codepoints") {
        // A real preview with 14 visible codepoints must remain committable.
        for (int i = 0; i < 12; ++i) CHECK(e.select(0) == NameEntrySuppressedSelection);
        const auto expected = std::string(u8"한글") + std::string(12, '1');
        CHECK(KoreanPlayerNamePreviewUtf8 == expected && e.length() == 14);
        CHECK(std::string(e.buffer()) == KoreanPlayerNamePreviewAlias && moveAttempts == 0);
        CHECK(e.select(NameEntryEndSelection) == NameEntryEndSelection);
        CHECK(moveAttempts == 1);
        checkSavedName(e, expected);
    } else if (test == "controls") {
        const auto before = e.storage;
        for (uint32_t i = 0x27; i <= 0x2A; ++i) CHECK(e.select(i) == i);
        CHECK(e.storage == before && moveAttempts == 0);
        CHECK(e.select(NameEntryBackspaceSelection) == NameEntrySuppressedSelection);
        CHECK(KoreanNameEntryComposer.Utf8() == u8"한그");
        CHECK(e.select(NameEntryEndSelection) == NameEntryEndSelection);
        checkSavedName(e, u8"한그");
    } else {
        // Model the stock parent cancelling and reusing the same object with
        // a different buffer. END is the first selection after re-entry.
        if (test == "reload_ascii") e.reload("NEW");
        else if (test == "reload_empty") e.reload("");
        else if (test == "reload_alias") e.reload(MakeKoreanPlayerNameAlias(u8"다른이", 0));
        else if (test == "reload_prefix") e.reload(std::string(KoreanPlayerNamePreviewAlias) + "Z");
        else if (test == "reload_token") e.reload(KoreanPlayerNamePreviewAlias);
        else if (test == "reload_unsupported") {
            e.reload(KoreanPlayerNamePreviewAlias);
            // No supported character has staged a new preview: the host
            // supplies no legacy byte table for this symbol.
            CHECK(e.select(0x24) == NameEntrySuppressedSelection);
            CHECK(KoreanPlayerNamePreviewUtf8.empty() && moveAttempts == 0);
        }
        else throw std::runtime_error("unknown case");
        const auto before = e.storage;
        const auto result = e.select(NameEntryEndSelection);
        if (e.storage != before || moveAttempts != 0)
            std::cerr << "stale END: buffer=" << e.buffer() << " moves=" << moveAttempts << '\n';
        CHECK(result == NameEntryEndSelection);
        CHECK(e.storage == before && moveAttempts == 0);
        CHECK(!fs::exists(KoreanPlayerNameSidecarPath()));
        expectNoPending();
    }
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    Module::ExePath = fs::current_path() / "synthetic.exe";
    try { exercise(argv[1]); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    return 0;
}
'''


class KoreanNameCommitTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.tmp.cleanup)
        cls.root = Path(cls.tmp.name)
        cls.exe = cls.root / ("dispatch.exe" if os.name == "nt" else "dispatch")
        original = SOURCE.read_text(encoding="utf-8")
        start = original.index("    static constexpr size_t NativePlayerNameFieldBytes")
        finish = original.index("    static std::string UnescapeField", start)
        cpp = cls.root / "dispatch.cpp"
        cpp.write_text(BEFORE + original[start:finish] + AFTER, encoding="utf-8")
        compiler = os.environ.get("CXX") or shutil.which("c++") or shutil.which("cl")
        if not compiler:
            raise RuntimeError("C++17 compiler required: set CXX to c++, clang++, or cl")
        if Path(compiler).name.lower() in ("cl", "cl.exe"):
            args = [compiler, "/std:c++17", "/EHsc", "/utf-8", str(cpp), "/Fe:" + str(cls.exe)]
        else:
            args = [compiler, "-std=c++17", "-Wall", "-Wextra", "-pedantic",
                    *shlex.split(os.environ.get("CXXFLAGS", "")), str(cpp), "-o", str(cls.exe)]
        subprocess.run(args, cwd=cls.root, check=True)

    def case(self, name):
        with tempfile.TemporaryDirectory(dir=self.root) as work:
            result = subprocess.run([str(self.exe), name], cwd=work,
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_one_shot_shift_consumed_by_each_digit(self):
        self.case("shift_digits")

    def test_one_shot_shift_consumed_by_space(self):
        self.case("shift_space")

    def test_shifted_letter_still_uses_shift_before_reset(self):
        self.case("shift_letter")

    def test_rejected_full_name_does_not_consume_shift(self):
        self.case("shift_full")

    def test_backspace_and_control_keys_do_not_consume_shift(self):
        self.case("shift_controls")

    def test_caps_lock_survives_digits_space_and_next_letter(self):
        self.case("caps_literals")

    def test_account_short_field_is_stock_only(self):
        self.case("account_short")

    def test_account_long_field_is_stock_only(self):
        self.case("account_long")

    def test_account_end_cannot_consume_local_preview_on_object_reuse(self):
        self.case("account_reuse")

    def test_layout_identity_is_not_just_capacity_or_flags(self):
        self.case("layout_controls")

    def test_reused_object_end_does_not_save_previous_name(self):
        for suffix in ("ascii", "empty", "alias", "prefix", "token"):
            with self.subTest(buffer=suffix):
                self.case("reload_" + suffix)

    def test_confirmed_preview_commits_and_reloads(self):
        self.case("commit")

    def test_blank_reentry_with_new_input_can_still_commit(self):
        self.case("blank_reentry_commit")

    def test_delete_to_empty_leaves_minimum_length_to_stock_end(self):
        self.case("delete_to_empty")

    def test_unchanged_stock_name(self):
        self.case("stock")

    def test_failed_save_keeps_preview_and_allows_retry(self):
        self.case("failed_save_retry")

    def test_edits_after_reentry_use_new_name(self):
        self.case("reload_then_edit")

    def test_reserved_token_with_stock_length_is_edited_as_ascii(self):
        self.case("reload_token_edit")

    def test_unsupported_input_does_not_commit_a_stock_token_as_preview(self):
        self.case("reload_unsupported")

    def test_fourteen_visible_codepoints_still_commit(self):
        self.case("fourteen_codepoints")

    def test_stock_controls_and_backspace(self):
        self.case("controls")


if __name__ == "__main__":
    unittest.main(verbosity=2)
