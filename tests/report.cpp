// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/report.hpp"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <cstdio>

int main(int argc, char **)
{
    QFile input;
    if (!input.open(stdin, QIODevice::ReadOnly)) return 1;
    auto data = QJsonDocument::fromJson(input.readAll()).object();
    if (data["schema"].toInt() != 1) return 2;
    tc::Run run;
    if (argc > 1) {
        run.live = true;
        run.freeBytes = 250000000;
        run.tracks = {1, 5};
        run.sources = {{"Private name A", 1, true, false, false, -10},
                       {"Private name B", 16, false, true, false, -10},
                       {"Private name C", 2, false, false, false, -10},
                       {"Private name D", 1, false, false, true, -10},
                       {"Private name E", 1, false, false, false, -118},
                       {"Private name F", 1, false, false, false, -42}};
    }
    const auto report = tc::evaluate(data, run);
    const auto text = report.text().toUtf8();
    std::fwrite(text.constData(), 1, size_t(text.size()), stdout);
    return 0;
}
