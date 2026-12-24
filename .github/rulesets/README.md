# Rulesets

These files record the rules on GitHub. GitHub does not read them. After changing
one, an admin applies it:

```sh
gh api repos/poopware-laboratories/poopwm/rulesets                # list the ids
gh api -X PUT repos/poopware-laboratories/poopwm/rulesets/<id> --input .github/rulesets/main.json
```

Nobody can bypass them, admins included. `v*` tags can't be moved or deleted, but
GitHub cannot require them to be signed.
