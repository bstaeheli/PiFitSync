#!/usr/bin/env bash

set -euo pipefail

usage() {
    echo "Usage: $0 -FilePath <plan-path>" >&2
    exit 1
}

file_path=""

while [[ $# -gt 0 ]]; do
    case "$1" in
        -FilePath)
            [[ $# -ge 2 ]] || usage
            file_path="$2"
            shift 2
            ;;
        -h|--help)
            usage
            ;;
        *)
            echo "Unknown argument: $1" >&2
            usage
            ;;
    esac
done

[[ -n "$file_path" ]] || usage
[[ -f "$file_path" ]] || {
    echo "FAIL: file not found: $file_path" >&2
    exit 1
}

mapfile -t required_sections <<'EOF'
## 1. Value Statement and Business Objective
## 2. Objective
## 3. Requirements & Constraints
## 4. Contracts
## 5. Backwards Compatibility
## 6. Testing Scope
## 7. Implementation Plan
## 8. Alternatives
## 9. Dependencies
## 10. Files
## 11. Tests
## 12. Risks
## 13. Assumptions
## 14. Open Questions
## 15. Approval & Sign-off
## 16. Traceability Map
EOF

if [[ "$(head -n 1 "$file_path")" != "---" ]]; then
    echo "FAIL: missing frontmatter start" >&2
    exit 1
fi

frontmatter_end_line="$(grep -n '^---$' "$file_path" | sed -n '2p' | cut -d: -f1)"
if [[ -z "$frontmatter_end_line" ]]; then
    echo "FAIL: missing frontmatter end" >&2
    exit 1
fi

for field in ID Origin UUID Status User_Approved Critic_Approved UAT_Approved DevOps_Committed; do
    if ! grep -q "^${field}:" "$file_path"; then
        echo "FAIL: missing frontmatter field ${field}" >&2
        exit 1
    fi
done

previous_line=0
for section in "${required_sections[@]}"; do
    section_line="$(grep -nF "$section" "$file_path" | head -n 1 | cut -d: -f1)"
    if [[ -z "$section_line" ]]; then
        echo "FAIL: missing section: $section" >&2
        exit 1
    fi
    if (( section_line <= previous_line )); then
        echo "FAIL: section out of order: $section" >&2
        exit 1
    fi
    previous_line="$section_line"
done

if ! grep -Eq '^\|[[:space:]]*Requirement[[:space:]]*\|[[:space:]]*Tasks[[:space:]]*\|[[:space:]]*Tests[[:space:]]*\|[[:space:]]*Risk[[:space:]]*\|[[:space:]]*Failure Mode[[:space:]]*\|[[:space:]]*$' "$file_path"; then
    echo "FAIL: missing traceability table header" >&2
    exit 1
fi

if ! grep -q 'BACKCOMPAT-' "$file_path"; then
    echo "FAIL: missing backwards compatibility decision" >&2
    exit 1
fi

if ! grep -q 'TEST-SCOPE-' "$file_path"; then
    echo "FAIL: missing testing scope entries" >&2
    exit 1
fi

if awk '/OPENQ-[0-9]+/ && $0 !~ /\[(RESOLVED|CLOSED)\]/ { exit 0 } END { exit 1 }' "$file_path"; then
    echo "FAIL: unresolved open questions remain" >&2
    exit 1
fi

echo "PASS: plan template validated: $file_path"
