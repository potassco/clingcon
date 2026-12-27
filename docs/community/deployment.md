---
icon: material/package-variant-closed
---

# Deployment

Packages are built and published by GitHub workflows, which are triggered
manually. Each workflow has an input `wip`, which is enabled by default and
publishes development packages:

| Workflow           | Release channel                          | Development channel (`wip`)         |
| :----------------- | :--------------------------------------- | :---------------------------------- |
| `conda.yaml`       | Anaconda, label `main` of potassco       | Anaconda, label `dev-20` of potassco |
| `cibw.yml`         | [PyPI](https://pypi.org/)                | [TestPyPI](https://test.pypi.org/)  |
| `deb.yml`          | PPA and Cloudsmith `potassco/stable`     | PPA and Cloudsmith `potassco/wip-20` |

The version of the packages is taken from the header
`lib/c-api/include/clingcon.h`.

## Documentation

The documentation is published to GitHub Pages by workflow `doc.yml` whenever
the `wip-20` branch is pushed. The workflow also compiles *clingcon* to
WebAssembly for the [demo](../demo.md). To enable this, go to the repository's
**Settings**, open **Pages**, and set the **Source** under **Build and
deployment** to **GitHub Actions**. The documentation is then available at
<https://docs.potassco.org/clingcon/>.
