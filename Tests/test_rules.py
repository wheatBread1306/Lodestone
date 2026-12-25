"""Source rules, checked with comments and strings removed."""
import pathlib
import re
import unittest

SOURCE = pathlib.Path(__file__).resolve().parent.parent / "Source"
FILES = sorted(p for p in SOURCE.rglob("*") if p.suffix in (".h", ".cpp"))

TRANSCENDENTAL = (r"\b(?:std\s*::\s*|::\s*)?(?:a?sinh?|a?cosh?|a?tanh?|atan2|exp2?|expm1|log(?:2|10|1p|b)?|pow|cbrt|"
                  r"hypot|polar|erfc?|[tl]gamma)[fl]?\s*\(")
JUCE_MATH = (r"\b(?:jmin|jmax|jlimit|jmap|jmap[A-Z]\w*|roundToInt\w*|Decibels|WindowingFunction|MathConstants|"
             r"degreesToRadians|radiansToDegrees|setSkew\w*|SmoothedValue|LinearSmoothedValue)\b|juce::dsp::FFT\b")


def code(path):
    """Blanks comments and strings (including raw strings). Keeps line numbers."""
    text = path.read_text(encoding="utf-8")
    pattern = r'R"(\w*)\(.*?\)\1"|//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"'
    return re.sub(pattern, lambda m: re.sub(r"[^\n]", " ", m.group()), text, flags=re.S)


def find(pattern, files):
    hits = []
    for path in files:
        for number, line in enumerate(code(path).splitlines(), 1):
            if re.search(pattern, line):
                hits.append(f"{path.relative_to(SOURCE)}:{number}: {line.strip()}")
    return hits


UNSUPPORTED = re.compile(r"GpuCanvas\.h:\d+: void \w+\(const juce::Path&, const juce::AffineTransform&\) override \{ jassertfalse; \}")


class RulesTest(unittest.TestCase):
    def assertNone(self, hits):
        self.assertEqual(hits, [], "\n" + "\n".join(hits))

    def test_no_stl_transcendentals(self):
        self.assertNone([h for h in find(TRANSCENDENTAL, FILES) if "FastMathApproximations::tanh(" not in h])

    def test_no_juce_math(self):
        self.assertNone(find(JUCE_MATH, FILES))

    def test_no_juce_path(self):
        # GpuCanvas may only declare the overrides JUCE requires
        self.assertNone([h for h in find(r"\bPath\b|PathStrokeType|RoundedRectangle|[a-z]Ellipse\b|strokePath|fillPath", FILES)
                        if not UNSUPPORTED.search(h)])

    def test_no_isnan(self):
        self.assertNone(find(r"\bis(?:nan|inf|finite|normal)\b", FILES))

    def test_audio_has_no_inheritance(self):
        audio = [p for p in FILES if "GUI" not in p.parts and not p.name.startswith("PluginEditor")]
        hits = [h for h in find(r"\b(?:class|struct)\s+\w+(?:\s+final)?\s*:(?!:)|\bvirtual\b", audio)
                if "class KeySnapAudioProcessor final : public juce::AudioProcessor" not in h]
        self.assertNone(hits)

    def test_dsp_does_not_use_juce_or_allocate(self):
        dsp = [p for p in FILES if "DSP" in p.parts]
        # JUCE's tanh approximation is allowed
        tanh = "juce::dsp::FastMathApproximations::tanh("
        self.assertNone([h for h in find(r"\bjuce\b|\bnew\b|(?<!= )\bdelete\b|std::vector|make_unique|make_shared|\bmalloc\b|mutex|"
                             r"\bthrow\b|std::function|std::string", dsp) if tanh not in h])

    def test_shaders_stand_alone(self):
        shaders = {p.name: p.read_text(encoding="utf-8") for p in (SOURCE / "GUI/Shaders").glob("*.wgsl")}
        for name, text in shaders.items():
            with self.subTest(name):
                self.assertIn("@vertex", text)
                self.assertIn("@fragment", text)
        params = [re.search(r"struct Params \{.*?\}", shaders[f"spectrum_{n}.wgsl"], re.S).group() for n in ("columns", "draw")]
        self.assertEqual(*params)
        self.assertNone(find(r"@vertex|@fragment", FILES) + [str(p) for p in FILES if "@fragment" in p.read_text(encoding="utf-8")])

    def test_checker_catches_violations(self):
        for text in ("std::sin(x)", "std::pow (a, b)", "exp(x)", "std::log10(x)", "::atan2(y, x)", "sinf(x)"):
            self.assertRegex(text, TRANSCENDENTAL)
        for text in ("ApproxMath::fast_exp(x)", "precise_log2(x)", "fast_atan2(y, x)", "using(x)"):
            self.assertNotRegex(text, TRANSCENDENTAL)
        for text in ("juce::jmin(a, b)", "juce::Decibels::x", "juce::dsp::FFT f"):
            self.assertRegex(text, JUCE_MATH)


if __name__ == "__main__":
    unittest.main()
