// native check of the grammar and the phrase table: D2D_LANG=RUS ./rus_test
#include "rus_text.hpp"
#include <cstdio>
using namespace d2d::rus;
int main() {
    const auto e = [](const char* s) { return to_cp1251(from_utf8(s)); };
    const struct { const char *in, *want; } t[] = {
        { "[ms]Короткий Меч", "Короткий Меч" },
        { "[fs]Острая[ms]Острый[ns]Острое[pl]Острые [ms]Короткий Меч Здоровья", "Острый Короткий Меч Здоровья" },
        { "[fs]Острая[ms]Острый[ns]Острое[pl]Острые [fs]Шапка", "Острая Шапка" },
        { "[fs]Острая[ms]Острый[ns]Острое[pl]Острые Стрелы", "Острый Стрелы" },
        { "[fs]Наполняющая Силой[ms]Наполняющий Силой[ns]Наполняющее Силой[pl]Наполняющие Силой [ns]Кольцо", "Наполняющее Силой Кольцо" },
        { "[FS]ОСТРАЯ[MS]ОСТРЫЙ[NS]ОСТРОЕ[PL]ОСТРЫЕ [PL]ПЕРЧАТКИ", "ОСТРЫЕ ПЕРЧАТКИ" },
        { "[fs]Острая[ms]Острый[ns]Острое[pl]Острые", "Острый" },
        { "a0n1a2:[fs]Костяная[ms]Костяной[ns]Костяное[pl]Костяные [ms]Убийца `Молотильщик`", "Костяной Убийца `Молотильщик`" },
        { "SEL+Y: Belt  SEL+X: Drop", "SEL+Y: Пояс  SEL+X: бросить" }, { "Rogue", "Rogue" } };
    int bad = 0;
    for (const auto& c : t) if (std::string(tr(e(c.in))) != e(c.want)) { ++bad; std::printf("FAIL %s\n", c.want); }
    std::printf("%d failed\n", bad);
    return bad;
}
