"""Overlay only the shared UX review cases onto an existing baseline checkout."""
from pathlib import Path
import re
import sys

CASES = ("uxClickMeasurements", "uxResponsiveLayouts", "uxCompleteImageSave", "uxAnalysisClickMeasurements")
INCLUDES = ("ux_review_workflow.inc", "ux_save_workflow.inc", "ux_analysis_workflow.inc")


def build_driver(source):
    declaration = re.search(r"(?m)^class SmokeTest final\b", source)
    main = re.search(r"(?m)^int main\(", source)
    if not declaration or not main or main.start() <= declaration.start():
        raise ValueError("Expected the baseline SmokeTest declaration and native Qt main.")
    slots = "\n".join("    void " + name + "();" for name in CASES)
    review = "\n".join('#include "' + name + '"' for name in INCLUDES)
    return (source[:declaration.start()] + "class SmokeTest final : public QObject {\n"
            "    Q_OBJECT\nprivate slots:\n" + slots + "\n};\n\n" + review + "\n\n" + source[main.start():])


def main():
    path = Path(sys.argv[1]).resolve(strict=True)
    # This edits one existing test driver, with no production source or directory changes.
    path.write_text(build_driver(path.read_text(encoding="utf-8-sig")), encoding="utf-8")


if __name__ == "__main__":
    main()
