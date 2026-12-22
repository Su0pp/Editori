// Example snippet files for tst_snippets.cpp; kept apart because moc trips over them.
#pragma once
static const char kList1[] = R"({"All": {"prefix": "all", "body": "x"}, "Go": {"scope": "go, rust", "prefix": "gg", "body": "x"}})";
static const char kList2[] = R"({"T": {"prefix": "team", "body": "x"}})";
static const char kList3[] = R"({"S": {"prefix": "wrong", "body": "x"}})";
static const char kList4[] = R"({"R": {"prefix": "rr", "body": "x"}})";
static const char kList5[] = R"({"Hello": {"prefix": "hello", "body": "Hello ${1:you} in $TM_FILENAME\n\t$0"}, "Dots": {"prefix": "#x", "body": "y"}})";
