export module shape:types;
export namespace shapes {
struct Shape {
    virtual double area() const = 0;
    virtual ~Shape() = default;
    static int count;
};
}
