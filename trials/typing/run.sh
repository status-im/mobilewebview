#!/bin/bash
# run.sh <clone with the tree> <program> <repeats>
here=$(cd "$(dirname "$0")" && pwd)
cp "$here/test_typing.py" "$1/test-app/e2e/"
mkdir -p results
uv run --with pytest-repeat --directory "$1/test-app/e2e" pytest --desktop --count "$3" --app="$2" --results="$PWD/results" test_typing.py > results/pytest.txt 2>&1
tail -1 results/pytest.txt
for person in "at once" "after the focus"; do
    for page in quiet busy; do
        echo "$person, $page page: $(grep -a '^FAILED' results/pytest.txt | grep -c "$person-$page") of $3 lost a letter or more"
    done
done
grep -a -E '^E  +(Assertion|- |\+ )' results/pytest.txt | sort | uniq -c | sort -rn | head
exit 0
