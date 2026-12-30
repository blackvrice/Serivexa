#include <serivexa/csv/Csv.hpp>
int main() {
    auto tbl = serivexa::csv::parse("a,b\n1,2\n");
    return (tbl && tbl->headers.size() == 2 && tbl->rows.size() == 1 && tbl->rows[0][1] == "2") ? 0 : 1;
}
