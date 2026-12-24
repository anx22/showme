# Contributing

Issues and pull requests are welcome in English or German.

## Reporting a problem

Please include your Windows version, CPU, graphics card and driver version. For a wrong reading, add the value from a second tool such as Task Manager, HWiNFO or GPU-Z, taken at the same moment.

Check screenshots and logs for personal data before you post them. Process names, network adapter names and paths can reveal more than intended.

## Changing code

Comments in the source code are written in German. Run `./build.ps1` before you open a pull request; it builds the release configuration and runs the tests.

Open an issue first if the change is larger than a fix. Every change has to respect these rules:

- No additional runtime dependencies.
- No telemetry and no network requests without an explicit action by the user.
- No made-up values. A missing sensor is reported as unavailable.
- Anything that runs permanently needs a before-and-after measurement of CPU time and memory.

## Project page

The page lives in `site/` as plain HTML, CSS and JavaScript, without a build step. Colours, type and spacing are defined in `site/assets/tokens.css`. The English and German versions are separate files and are updated together. Its program images come from `docs/images/` and are copied to `site/images/` when the page is published. To preview it:

```
cp -r docs/images site/images
python -m http.server --directory site
```

By contributing, you agree that your contribution is published under GPL-3.0.
