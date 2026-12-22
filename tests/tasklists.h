// Example task lists for tst_tasks.cpp; kept apart because moc trips over them.
#pragma once
static const char kOwnList[] = R"({ "tasks": [
            { "name": "One", "command": "run ${file} \"${file}\" '${file}' ${HOME} ${lineNumber}", "dir": "sub", "env": {"F": "${fileBasename}"} },
            { "command": "echo x" }, { "name": "empty" },
            { "name": "Ask", "command": "x ${input:who}" }, // comment
        ] })";
static const char kVsCodeList[] = R"({ "version": "2.0.0", "tasks": [
            { "label": "sh", "type": "shell", "command": "ls", "args": ["-l", "a b", "$HOME"] },
            { "label": "proc", "type": "process", "command": "ls", "args": ["$HOME"], "options": {"cwd": "${workspaceFolder}/w"} },
            { "label": "both", "dependsOn": ["sh"] }, { "label": "ext", "type": "gulp" },
            { "type": "npm", "script": "dev" }, { "label": "lin", "command": "no", "linux": { "command": "yes" } } ] })";
