def fibonacci(count):
    a = 0
    b = 1
    for index in range(count):
        print(a)
        next_value = a + b
        a = b
        b = next_value


fibonacci(10)
