export module shape:circle;
import :types;
export namespace shapes {
struct Circle : Shape {
    double r;
    explicit Circle(double radius) : r(radius) { ++count; }
    double area() const override { return 3 * r * r; }
};
}
