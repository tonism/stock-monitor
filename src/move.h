#pragma once
#include "quotes.h"

struct MoveView {
    bool ok;
    bool hours24;
    float last;
    float ref;
    float change;
    float pct;
    float lo;
    float hi;
};

int MovePanelHeight(UINT dpi, int rowH);
void MoveBuild(const QuoteSeries& series, MoveView* view);
