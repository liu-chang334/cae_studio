#include <MainWindow.h>
#include <QApplication>

#ifdef _WIN64
#include "PardisoSolver.h"
#include <cmath>
#include <string_view>

// 发布包自检，必须实际完成分解和回代，并验证运行库来自解压目录。
static int checkPardiso() {
    if (!linalg::PardisoSolver::available())
        return 2;
    try {
        linalg::SparseMatrixX matrix(2, 2);
        matrix.insert(0, 0) = 4.0;
        matrix.insert(1, 0) = 1.0;
        matrix.insert(1, 1) = 3.0;
        linalg::PardisoSolver solver;
        solver.factorize(matrix);
        const auto x = solver.solve({6.0, 7.0});
        if (std::abs(x[0] - 1.0) > 1e-12 || std::abs(x[1] - 2.0) > 1e-12)
            return 3;
        return linalg::PardisoSolver::bundledRuntimeLoaded() ? 0 : 4;
    } catch (const std::exception &) {
        return 5;
    }
}
#endif

int main(int argc, char *argv[]) {
#ifdef _WIN64
    if (argc == 2 && std::string_view(argv[1]) == "--check-pardiso")
        return checkPardiso();
#endif
    QApplication app(argc, argv);
    MainWindow mainWindow;

    const auto args = app.arguments();
    if (args.size() == 3 && args[1] == "--check-project")
        return mainWindow.checkProject(args[2]);
    mainWindow.showMaximized();
    if (args.size() == 2 && args[1].endsWith(".caeproj", Qt::CaseInsensitive))
        mainWindow.loadProject(args[1]);

    return app.exec();
}
